//
// Created by jinghuan on 8/24/21.
//

#include <vector>

#include "rocksdb/utilities/report_agent.h"

namespace ROCKSDB_NAMESPACE {

DOTA_Tuner::~DOTA_Tuner() = default;
void DOTA_Tuner::DetectTuningOperations(
    int secs_elapsed, std::vector<ChangePoint> *change_list_ptr) {
  current_sec = secs_elapsed;
  //  UpdateSystemStats();
  SystemScores current_score = ScoreTheSystem();
  UpdateMaxScore(current_score);
  scores.push_back(current_score);
  gradients.push_back(current_score - scores.front());

  auto thread_stat = LocateThreadStates(current_score);
  auto batch_stat = LocateBatchStates(current_score);

  AdjustmentTuning(change_list_ptr, current_score, thread_stat, batch_stat);
  // decide the operation based on the best behavior and last behavior
  // update the histories
  last_thread_states = thread_stat;
  last_batch_stat = batch_stat;
  tuning_rounds++;
}
ThreadStallLevels DOTA_Tuner::LocateThreadStates(SystemScores &score) {
  if (score.memtable_speed < max_scores.memtable_speed * 0.7) {
    // speed is slower than before, performance is in the stall area
    if (score.immutable_number >= 1) {
      if (score.flush_speed_avg <= max_scores.flush_speed_avg * 0.5) {
        // it's not influenced by the flushing speed
        if (current_opt.max_background_jobs > 6) {
          return kBandwidthCongestion;
        }
        //        else { 
        //          return kLowFlush;
        //        }
      } else if (score.l0_num > 0.5) {
        // it's in the l0 stall
        return kL0Stall;
      }
    }
  } else if (score.compaction_idle_time > 2.5) {
    return kIdle;
  }
  return kGoodArea;
}

BatchSizeStallLevels DOTA_Tuner::LocateBatchStates(SystemScores &score) {
  if (score.memtable_speed < max_scores.memtable_speed * 0.7) {
    if (score.flush_speed_avg < max_scores.flush_speed_avg * 0.5) {
      if (score.active_size_ratio > 0.5 && score.immutable_number >= 1) {
        return kTinyMemtable;
      } else if (current_opt.max_background_jobs > 6 || score.l0_num > 0.9) {
        return kTinyMemtable;
      }
    }
  } else if (score.flush_numbers < max_scores.flush_numbers * 0.3) {
    return kOverFrequent;
  }

  return kStallFree;
};

SystemScores DOTA_Tuner::ScoreTheSystem() {
  UpdateSystemStats();
  SystemScores current_score;

  uint64_t total_mem_size = 0;
  uint64_t active_mem = 0;
  running_db_->GetIntProperty("rocksdb.size-all-mem-tables", &total_mem_size);
  running_db_->GetIntProperty("rocksdb.cur-size-active-mem-table", &active_mem);

  current_score.active_size_ratio =
      (double)active_mem / (double)current_opt.write_buffer_size;
  current_score.immutable_number =
      cfd->imm() == nullptr ? 0 : cfd->imm()->NumNotFlushed();

  std::vector<FlushMetrics> flush_metric_list;

  auto flush_result_length =
      running_db_->immutable_db_options().flush_stats->size();


  auto compaction_result_length =
      running_db_->immutable_db_options().job_stats->size();

  for (uint64_t i = flush_list_accessed; i < flush_result_length; i++) {
    auto temp = flush_list_from_opt_ptr->at(i);
    current_score.flush_min =
        std::min(current_score.flush_speed_avg, current_score.flush_min);
    flush_metric_list.push_back(temp);
    current_score.flush_speed_avg += temp.write_out_bandwidth;
    current_score.disk_bandwidth += temp.total_bytes;
    last_non_zero_flush = temp.write_out_bandwidth;
    if (current_score.l0_num > temp.l0_files) {
      current_score.l0_num = temp.l0_files;
    }
  }
  int l0_compaction = 0;
  auto num_new_flushes = (flush_result_length - flush_list_accessed);
  current_score.flush_numbers = num_new_flushes;

  while (total_mem_size < last_unflushed_bytes) {
    total_mem_size += current_opt.write_buffer_size;
  }
  current_score.memtable_speed += (total_mem_size - last_unflushed_bytes);

  current_score.memtable_speed /= tuning_gap;
  current_score.memtable_speed /= kMicrosInSecond;  // we use MiB to calculate

  uint64_t max_pending_bytes = 0;

  last_unflushed_bytes = total_mem_size;
  for (uint64_t i = compaction_list_accessed; i < compaction_result_length;
       i++) {
    auto temp = compaction_list_from_opt_ptr->at(i);
    if (temp.input_level == 0) {
      current_score.l0_drop_ratio += temp.drop_ratio;
      l0_compaction++;
    }
    if (temp.current_pending_bytes > max_pending_bytes) {
      max_pending_bytes = temp.current_pending_bytes;
    }
    current_score.disk_bandwidth += temp.total_bytes;
  }

  // flush_speed_avg,flush_speed_var,l0_drop_ratio
  if (num_new_flushes != 0) {
    auto avg_flush = current_score.flush_speed_avg / num_new_flushes;
    current_score.flush_speed_avg /= num_new_flushes;
    for (auto item : flush_metric_list) {
      current_score.flush_speed_var += (item.write_out_bandwidth - avg_flush) *
                                       (item.write_out_bandwidth - avg_flush);
    }
    current_score.flush_speed_var /= num_new_flushes;
    current_score.flush_gap_time /= (kMicrosInSecond * num_new_flushes);
  }

  if (l0_compaction != 0) {
    current_score.l0_drop_ratio /= l0_compaction;
  }
  // l0_num

  current_score.l0_num = (double)(vfs->NumLevelFiles(vfs->base_level())) /
                         current_opt.level0_slowdown_writes_trigger;
  //std::cout << "currenct score, l0 number" << current_score.l0_num <<std::endl;
  //  current_score.l0_num = l0_compaction == 0 ? current_score.l0_num : 0;
  // disk bandwidth,estimate_pending_bytes ratio
  current_score.disk_bandwidth /= kMicrosInSecond;

  current_score.estimate_compaction_bytes =
      (double)vfs->estimated_compaction_needed_bytes() /
      current_opt.soft_pending_compaction_bytes_limit;

  auto flush_thread_idle_list = *env_->GetThreadPoolWaitingTime(Env::HIGH);
  auto compaction_thread_idle_list = *env_->GetThreadPoolWaitingTime(Env::LOW);
  std::unordered_map<int, uint64_t> thread_idle_time;
  uint64_t temp = flush_thread_idle_list.size();
  for (uint64_t i = last_flush_thread_len; i < temp; i++) {
    auto temp_entry = flush_thread_idle_list[i];
    auto value = temp_entry.second;
    current_score.flush_idle_time += value;
  }
  temp = compaction_thread_idle_list.size();
  for (uint64_t i = last_compaction_thread_len; i < temp; i++) {
    auto temp_entry = compaction_thread_idle_list[i];
    auto value = temp_entry.second;
    current_score.compaction_idle_time += value;
  }
  if (current_flush_threads_ > 0) {
    current_score.flush_idle_time /= (current_flush_threads_ * kMicrosInSecond);
  }
  if (current_compaction_threads_ > 0) {
    current_score.compaction_idle_time /=
        (current_compaction_threads_ * kMicrosInSecond);
  }

  // clean up
  flush_list_accessed = flush_result_length;
  compaction_list_accessed = compaction_result_length;
  last_compaction_thread_len = compaction_thread_idle_list.size();
  last_flush_thread_len = flush_thread_idle_list.size();
  return current_score;
}

void DOTA_Tuner::AdjustmentTuning(std::vector<ChangePoint> *change_list,
                                  SystemScores &score,
                                  ThreadStallLevels thread_levels,
                                  BatchSizeStallLevels batch_levels) {
  // tune for thread number
  auto tuning_op = VoteForOP(score, thread_levels, batch_levels);
  // tune for memtable
  FillUpChangeList(change_list, tuning_op);
}

TuningOP DOTA_Tuner::VoteForOP(SystemScores& current_score,
                               ThreadStallLevels thread_level,
                               BatchSizeStallLevels batch_level) {
  (void)current_score;
  TuningOP op{kKeep, kKeep, kKeep, kKeep};

  const bool is_l0_stall = thread_level == kL0Stall;
  const bool is_ps_stall =
      thread_level == kPendingBytes || batch_level == kOverFrequent;
  const bool is_mt_stall =
      thread_level == kBandwidthCongestion || batch_level == kTinyMemtable;

  if (is_l0_stall) {
    // L0 stall (L0O): ramp up compaction and reduce flush threads.
    op.CompactionThreadOp = kLinearIncrease;
    op.FlushThreadOp = kHalf;
    return op;
  }

  if (is_ps_stall) {
    // PS stall (RDO): heavier compaction paired with smaller memtable / larger SST.
    op.BatchOp = kHalf;
    op.SSTableOp = kLinearIncrease;
    op.CompactionThreadOp = kLinearIncrease;
    return op;
  }

  if (is_mt_stall) {
    // MT stall (MMO): give flush more horsepower, shrink SST, grow memtable.
    op.BatchOp = kLinearIncrease;
    op.SSTableOp = kHalf;
    op.CompactionThreadOp = kHalf;
    op.FlushThreadOp = kLinearIncrease;
    return op;
  }

  // Conservative defaults for other areas (idle, good area, etc.).
  if (thread_level == kIdle) {
    op.CompactionThreadOp = kHalf;
  }
  return op;
}

inline void DOTA_Tuner::SetBatchSize(std::vector<ChangePoint> *change_list,
                                     uint64_t memtable_target,
                                     uint64_t sstable_target) {
  ChangePoint memtable_size_cp;
  ChangePoint L1_total_size;
  ChangePoint sst_size_cp;
  //  ChangePoint write_buffer_number;

  sst_size_cp.opt = sst_size;
  L1_total_size.opt = total_l1_size;
  // adjust the memtable size
  memtable_size_cp.db_width = false;
  memtable_size_cp.opt = memtable_size;

  memtable_target = std::max(memtable_target, min_memtable_size);
  memtable_target = std::min(memtable_target, max_memtable_size);
  sstable_target = std::max(sstable_target, min_sstable_size);
  sstable_target = std::min(sstable_target, max_memtable_size);

  memtable_size_cp.value = std::to_string(memtable_target);
  sst_size_cp.value = std::to_string(sstable_target);

  // calculate the total size of L1
  uint64_t l1_size = current_opt.level0_file_num_compaction_trigger *
                     current_opt.min_write_buffer_number_to_merge *
                     sstable_target;

  L1_total_size.value = std::to_string(l1_size);
  sst_size_cp.db_width = false;
  L1_total_size.db_width = false;

  //  change_list->push_back(write_buffer_number);
  change_list->push_back(memtable_size_cp);
  change_list->push_back(L1_total_size);
  change_list->push_back(sst_size_cp);
}

void DOTA_Tuner::FillUpChangeList(std::vector<ChangePoint> *change_list,
                                  TuningOP op) {
  uint64_t memtable_target = current_opt.write_buffer_size;
  uint64_t sstable_target = current_opt.target_file_size_base;
  bool memtable_changed = false;
  bool sstable_changed = false;

  switch (op.BatchOp) {
    case kLinearIncrease:
      memtable_target += default_opts.write_buffer_size;
      memtable_changed = true;
      break;
    case kHalf:
      memtable_target /= 2;
      memtable_changed = true;
      break;
    case kKeep:
      break;
  }

  switch (op.SSTableOp) {
    case kLinearIncrease: {
      uint64_t step =
          default_opts.target_file_size_base > 0
              ? default_opts.target_file_size_base
              : std::max<uint64_t>(sstable_target, 1);
      sstable_target += step;
      sstable_changed = true;
      break;
    }
    case kHalf:
      sstable_target /= 2;
      sstable_changed = true;
      break;
    case kKeep:
      break;
  }

  // Thread tuning (flush/compaction with shared cap)
  int new_flush_threads = current_flush_threads_;
  switch (op.FlushThreadOp) {
    case kLinearIncrease:
      new_flush_threads += 1;
      break;
    case kHalf:
      new_flush_threads /= 2;
      break;
    case kKeep:
      break;
  }
  new_flush_threads = std::max(1, new_flush_threads);
  new_flush_threads =
      std::min(new_flush_threads, std::min(max_thread, max_flush_thread_cap));

  if (new_flush_threads > current_flush_threads_ && !memtable_changed) {
    uint64_t step =
        default_opts.write_buffer_size > 0 ? default_opts.write_buffer_size
                                           : current_opt.write_buffer_size;
    if (step == 0) {
      step = min_sstable_size;
    }
    memtable_target += step;
    memtable_changed = true;
  }

  int new_compaction_threads = current_compaction_threads_;
  switch (op.CompactionThreadOp) {
    case kLinearIncrease:
      new_compaction_threads += 2;
      break;
    case kHalf:
      new_compaction_threads /= 2;
      break;
    case kKeep:
      break;
  }
  new_compaction_threads = std::max(min_thread, new_compaction_threads);
  new_compaction_threads = std::min(max_thread, new_compaction_threads);

  const int total_limit = max_thread;
  if (new_flush_threads + new_compaction_threads > total_limit) {
    int max_compaction_allowed = total_limit - new_flush_threads;
    if (max_compaction_allowed < min_thread) {
      // shrink flush threads to leave room for minimum compaction threads
      max_compaction_allowed = min_thread;
      int max_flush_allowed = total_limit - max_compaction_allowed;
      max_flush_allowed = std::max(1, max_flush_allowed);
      new_flush_threads = std::min(new_flush_threads, max_flush_allowed);
    }
    int compaction_target =
        std::max(min_thread, total_limit - new_flush_threads);
    new_compaction_threads =
        std::min(new_compaction_threads, compaction_target);
  }

  if (new_flush_threads + new_compaction_threads > total_limit) {
    int excess = new_flush_threads + new_compaction_threads - total_limit;
    int reducible = new_compaction_threads - min_thread;
    if (reducible >= excess) {
      new_compaction_threads -= excess;
      excess = 0;
    } else {
      new_compaction_threads = min_thread;
      excess = new_flush_threads + new_compaction_threads - total_limit;
    }
    if (excess > 0) {
      new_flush_threads = std::max(1, new_flush_threads - excess);
    }
  }

  if (memtable_changed || sstable_changed) {
    SetBatchSize(change_list, memtable_target, sstable_target);
  }

  if (new_flush_threads != current_flush_threads_) {
    env_->SetBackgroundThreads(new_flush_threads, Env::HIGH);
    current_flush_threads_ = new_flush_threads;
  }
  if (new_compaction_threads != current_compaction_threads_) {
    env_->SetBackgroundThreads(new_compaction_threads, Env::LOW);
    current_compaction_threads_ = new_compaction_threads;
  }
}

SystemScores SystemScores::operator-(const SystemScores &a) {
  SystemScores temp;

  temp.memtable_speed = this->memtable_speed - a.memtable_speed;
  temp.active_size_ratio = this->active_size_ratio - a.active_size_ratio;
  temp.immutable_number = this->immutable_number - a.immutable_number;
  temp.flush_speed_avg = this->flush_speed_avg - a.flush_speed_avg;
  temp.flush_speed_var = this->flush_speed_var - a.flush_speed_var;
  temp.l0_num = this->l0_num - a.l0_num;
  temp.l0_drop_ratio = this->l0_drop_ratio - a.l0_drop_ratio;
  temp.estimate_compaction_bytes =
      this->estimate_compaction_bytes - a.estimate_compaction_bytes;
  temp.disk_bandwidth = this->disk_bandwidth - a.disk_bandwidth;
  temp.compaction_idle_time =
      this->compaction_idle_time - a.compaction_idle_time;
  temp.flush_idle_time = this->flush_idle_time - a.flush_idle_time;
  temp.flush_gap_time = this->flush_gap_time - a.flush_gap_time;
  temp.flush_numbers = this->flush_numbers - a.flush_numbers;

  return temp;
}

SystemScores SystemScores::operator+(const SystemScores &a) {
  SystemScores temp;
  temp.flush_numbers = this->flush_numbers + a.flush_numbers;
  temp.memtable_speed = this->memtable_speed + a.memtable_speed;
  temp.active_size_ratio = this->active_size_ratio + a.active_size_ratio;
  temp.immutable_number = this->immutable_number + a.immutable_number;
  temp.flush_speed_avg = this->flush_speed_avg + a.flush_speed_avg;
  temp.flush_speed_var = this->flush_speed_var + a.flush_speed_var;
  temp.l0_num = this->l0_num + a.l0_num;
  temp.l0_drop_ratio = this->l0_drop_ratio + a.l0_drop_ratio;
  temp.estimate_compaction_bytes =
      this->estimate_compaction_bytes + a.estimate_compaction_bytes;
  temp.disk_bandwidth = this->disk_bandwidth + a.disk_bandwidth;
  temp.compaction_idle_time =
      this->compaction_idle_time + a.compaction_idle_time;
  temp.flush_idle_time = this->flush_idle_time + a.flush_idle_time;
  temp.flush_gap_time = this->flush_gap_time + a.flush_gap_time;
  return temp;
}

SystemScores SystemScores::operator/(const int &a) {
  SystemScores temp;

  temp.memtable_speed = this->memtable_speed / a;
  temp.active_size_ratio = this->active_size_ratio / a;
  temp.immutable_number = this->immutable_number / a;
  temp.l0_num = this->l0_num / a;
  temp.l0_drop_ratio = this->l0_drop_ratio / a;
  temp.estimate_compaction_bytes = this->estimate_compaction_bytes / a;
  temp.disk_bandwidth = this->disk_bandwidth / a;
  temp.compaction_idle_time = this->compaction_idle_time / a;
  temp.flush_idle_time = this->flush_idle_time / a;

  temp.flush_speed_avg = this->flush_numbers == 0
                             ? 0
                             : this->flush_speed_avg / this->flush_numbers;
  temp.flush_speed_var = this->flush_numbers == 0
                             ? 0
                             : this->flush_speed_var / this->flush_numbers;
  temp.flush_gap_time =
      this->flush_numbers == 0 ? 0 : this->flush_gap_time / this->flush_numbers;

  return temp;
}

FEAT_Tuner::~FEAT_Tuner() = default;

void FEAT_Tuner::DetectTuningOperations(int /*secs_elapsed*/,
                                        std::vector<ChangePoint> *change_list) {
  //   first, we tune only when the flushing speed is slower than before
  auto current_score = this->ScoreTheSystem();
  if (current_score.flush_speed_avg == 0) return ;
  scores.push_back(current_score);
  if (scores.size() == 1) {
    return;
  }
  this->UpdateMaxScore(current_score);
  if (scores.size() >= (size_t)this->score_array_len) {
    // remove the first record
    scores.pop_front();
  }
  CalculateAvgScore();

  current_score_ = current_score;

  //  std::cout << current_score_.flush_speed_avg<< std::endl;


  //  std::cout << current_score_.memtable_speed << "/" <<
  //  avg_scores.memtable_speed
  //            << std::endl;

  //<=avg_scores.memtable_speed * TEA_slow_flush) {

  if (current_score_.flush_speed_avg > 0) {
    TuningOP result{kKeep, kKeep, kKeep, kKeep};
    if (TEA_enable) {
      result = TuneByTEA();
    }
    if (FEA_enable) {
      TuningOP fea_result = TuneByFEA();
      result.BatchOp = fea_result.BatchOp;
    }
    FillUpChangeList(change_list, result);
  }
}

SystemScores FEAT_Tuner::normalize(SystemScores &origin_score) {
  return origin_score;
}

TuningOP FEAT_Tuner::TuneByTEA() {
  // the flushing speed is low.
  TuningOP result{kKeep, kKeep, kKeep, kKeep};

  if (current_score_.immutable_number >= 1) {
    result.FlushThreadOp = kLinearIncrease;
  }

  if (current_score_.flush_speed_avg <
          max_scores.flush_speed_avg * TEA_slow_flush &&
      current_score_.flush_speed_avg > 0) {
    result.CompactionThreadOp = kHalf;
    std::cout << "slow flush, decrease compaction thread" << std::endl;
  }

  if (current_score_.estimate_compaction_bytes >= 1 ||
      current_score_.l0_num >= 1) {
    result.CompactionThreadOp = kLinearIncrease;
    std::cout << "lo/ro increase, compaction thread" << std::endl;
  }

  return result;
}

TuningOP FEAT_Tuner::TuneByFEA() {
  TuningOP negative_protocol{kKeep, kKeep, kKeep, kKeep};

  if (current_score_.flush_speed_avg <
          max_scores.flush_speed_avg * TEA_slow_flush ||
      current_score_.immutable_number > 1) {
    negative_protocol.BatchOp = kLinearIncrease;
    std::cout << "slow flushing, increase batch" << std::endl;
  }

  if (current_score_.estimate_compaction_bytes >= 1) {
    negative_protocol.BatchOp = kHalf;
    std::cout << "ro, decrease batch" << std::endl;
  }
  return negative_protocol;
}
void FEAT_Tuner::CalculateAvgScore() {
  SystemScores result;
  for (auto score : scores) {
    result = result + score;
  }
  if (scores.size() > 0) result = result / scores.size();
  this->avg_scores = result;
}

}  // namespace ROCKSDB_NAMESPACE
