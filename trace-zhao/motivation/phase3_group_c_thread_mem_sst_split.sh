#!/usr/bin/env bash
set -euo pipefail

# ===== Experiment metadata =====
phase_name="phase3_groupC_thread_mem_sst_split"
unis=(1)
use_rtc=(0)
number_of_runs=1

# 线程配置沿用 Phase 2 Group B，后续可按需扩展
thread_split_pairs=(
  "4:9"
  "5:9"
  "6:9"
  "7:9"
  "8:9"
  "9:9"
  "3:9"
  # "2:10"
  # "3:9"
  # "4:8"
  # "6:6"
  # "10:2"
  # "9:3"
  # "8:4"
  # "6:6"
)

# Memtable / SSTable 组合（单位 MB）
mem_sst_pairs=(
  "64:64"
  "512:64"
  "64:512"
)

# Shared db_bench configuration
bench_value="1000"
bench_compression="none"
bench_key="16"
bench_benchmarks="fillrandom,flush,waitforcompaction,stats,sstables"
bench_nums=(100000000)
open_files_limit=2000

source "/home/eros/forRTC/rocksdb/trace-zhao/test_sh/monitor.sh"

current_time=$(date +"%d-%H-%M")
bench_db_base="/mnt/new1/adoc-motivation/"
output_dir="/home/eros/forRTC/new-middle/adoc/cpu/"
log_file_dir="/home/eros/forRTC/new-middle/adoc-motivation/${bench_nums}-${phase_name}-${current_time}-${bench_key}/"
mkdir -p "$log_file_dir"
mkdir -p "$output_dir"

summary_log="${output_dir}${phase_name}_${bench_nums}m_cpu_mem_totals_${current_time}.csv"
echo "elapsed_seconds,use_rtc,uni,num,memtable_mb,sstable_mb,flush_threads,compaction_threads,total_threads,round,cpu_percent,user_seconds,sys_seconds,max_rss_kb" > "$summary_log"

bench_file_path="/home/eros/forRTC/adoc/db_bench"
if [[ ! -f "${bench_file_path}" ]]; then
  echo "Error: ${bench_file_path} not found!" >&2
  exit 1
fi

for num in "${bench_nums[@]}"; do
  for uni in "${unis[@]}"; do
    for pair in "${mem_sst_pairs[@]}"; do
      mem_mb="${pair%%:*}"
      sst_mb="${pair##*:}"
      mem_bytes=$((mem_mb * 1024 * 1024))
      sst_bytes=$((sst_mb * 1024 * 1024))

      for split in "${thread_split_pairs[@]}"; do
        flush_threads="${split%%:*}"
        comp_threads="${split##*:}"
        total_threads=$((flush_threads + comp_threads))

        for round in $(seq 1 $number_of_runs); do
          for rtc in "${use_rtc[@]}"; do
            log_file="${log_file_dir}out_${phase_name}_${num}_uni${uni}_rtc${rtc}_mem${mem_mb}MB_sst${sst_mb}MB_flush${flush_threads}_comp${comp_threads}_round${round}.log"
            bench_file="${bench_db_base}${phase_name}_${num}_uni${uni}_rtc${rtc}_mem${mem_mb}MB_sst${sst_mb}MB_flush${flush_threads}_comp${comp_threads}_round${round}"

            const_params=" \
              --db=$bench_file \
              --key_size=$bench_key \
              --value_size=$bench_value \
              --benchmarks=$bench_benchmarks \
              --num=$num \
              --compression_type=$bench_compression \
              --write_buffer_size=$mem_bytes \
              --target_file_size_base=$sst_bytes \
              --max_background_compactions=$comp_threads \
              --max_background_flushes=$flush_threads \
              --max_background_jobs=$total_threads \
              --open_files=$open_files_limit \
              --statistics \
              --stats_interval_seconds=1 \
              --histogram "

            sudo sh -c 'echo 3 > /proc/sys/vm/drop_caches'
            echo "[INFO] [$phase_name] round=$round uni=$uni rtc=${rtc} mem=${mem_mb}MB sst=${sst_mb}MB flush=${flush_threads} comp=${comp_threads}" | tee -a "$log_file"

            start_time=$(date +%s)
            cmd="$bench_file_path $const_params"
            echo "$cmd" >> "$log_file"

            tmp_time="$(mktemp)"

            monitor_prefix="${log_file_dir}monitor_${phase_name}_${num}_uni${uni}_rtc${rtc}_mem${mem_mb}MB_sst${sst_mb}MB_flush${flush_threads}_comp${comp_threads}_round${round}"

            bash -c "$cmd" >> "$log_file" 2>&1 &
            bench_pid=$!

            start_monitors "$bench_pid" "$monitor_prefix" "$bench_file" "sdb"

            /usr/bin/time -v -o "$tmp_time" tail --pid="$bench_pid" -f /dev/null

            stop_monitors "$monitor_prefix"

            end_time=$(date +%s)
            elapsed=$(( end_time - start_time ))

            cpu_percent=$(awk -F': *' '/Percent of CPU this job got/ {gsub("%","",$2); print $2}' "$tmp_time")
            user_sec=$(awk -F': *' '/User time \(seconds\)/ {print $2}' "$tmp_time")
            sys_sec=$(awk -F': *' '/System time \(seconds\)/ {print $2}' "$tmp_time")
            max_rss=$(awk -F': *' '/Maximum resident set size/ {print $2}' "$tmp_time")

            [[ -z "$cpu_percent" ]] && cpu_percent="0"
            [[ -z "$user_sec" ]] && user_sec="0"
            [[ -z "$sys_sec" ]] && sys_sec="0"
            [[ -z "$max_rss" ]] && max_rss="0"

            echo "${elapsed},${rtc},${uni},${num},${mem_mb},${sst_mb},${flush_threads},${comp_threads},${total_threads},${round},${cpu_percent},${user_sec},${sys_sec},${max_rss}" >> "$summary_log"
            if [[ -d "$bench_file" ]]; then
              log_dump_prefix="${log_file_dir}db_log_${phase_name}_${num}_uni${uni}_rtc${rtc}_mem${mem_mb}MB_sst${sst_mb}MB_flush${flush_threads}_comp${comp_threads}_round${round}"
              for db_log in "$bench_file"/LOG*; do
                [[ -e "$db_log" ]] || continue
                cp "$db_log" "${log_dump_prefix}_$(basename "$db_log")"
              done
              rm -rf "$bench_file"
            fi
            rm -f "$tmp_time"
          done
        done
      done
    done
  done
done
