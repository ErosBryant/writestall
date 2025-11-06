#!/bin/sh

tea=(1)
fea=(1)
bench_value="1000"
bench_compression="none"  # "snappy,none"
bench_key="24"
bench_benchmarks="readrandom,stats"
bench_nums=(100000000)

threads=(2)
unis=(1)
use_rtc=(0)
number_of_runs=1


# 모니터링 헬퍼 로드 (monitor.sh가 같은 폴더에 있다고 가정)
source "$(dirname "$0")/monitor.sh"



current_time=$(date +"%d-%H-%M")
bench_db_base="/mnt/new1/adoc/"
output_dir="/home/eros/forRTC/new-middle/adoc/cpu/"
log_file_dir="/home/eros/forRTC/new-middle/adoc/150M-${current_time}/"
mkdir -p "$log_file_dir"
mkdir -p "$output_dir"

summary_log="${output_dir}150m_cpu_mem_totals_${current_time}.csv"
echo "elapsed_seconds,use_rtc,uni,num,thread,round,cpu_percent,user_seconds,sys_seconds,max_rss_kb" > "$summary_log"

bench_file_path="/home/eros/forRTC/adoc/db_bench"
if [ ! -f "${bench_file_path}" ]; then
  echo "Error: ${bench_file_path} not found!"
  exit 1
fi

for num in "${bench_nums[@]}"; do
  for utea in "${tea[@]}"; do
    for ufea in "${fea[@]}"; do
      for rtc in "${use_rtc[@]}"; do
        for thread in "${threads[@]}"; do
          for round in $(seq 1 $number_of_runs); do
            log_file=${log_file_dir}out_${num}_uni${uni}_t${utea}_b${ufea}_r${rtc}_thread${thread}_round${round}.log
            bench_file="${bench_db_base}${num}_uni${uni}_t${utea}_b${ufea}_use_rtc_thread${thread}_round${round}"

            
            const_params=" \
              --db=/mnt/new1/adoc/100000000_uni_t1_b1_thread2_round1/ \
              --key_size=$bench_key \
              --value_size=$bench_value \
              --benchmarks=$bench_benchmarks \
              --num=$num \
              --bloom_bits=10 \
              --level0_file_num_compaction_trigger=5 \
              --compression_type=$bench_compression \
              --max_background_jobs=$thread \
              --statistics \
              --is_rtc=0 \
              --use_existing_db=1 \
              --histogram " 

              # --stats_interval_seconds=1 \

            sudo sh -c 'echo 3 > /proc/sys/vm/drop_caches'
            echo "[INFO] Running round $round, uni=$uni, rtc=$rtc, t${utea}_b${ufea}_ r${rtc} threads=$thread" | tee -a "$log_file"

            start_time=$(date +%s)
            cmd="$bench_file_path $const_params"
            echo "$cmd" >> "$log_file"

            tmp_time="$(mktemp)"

            # 모니터링 로그 파일 prefix
            monitor_prefix="${log_file_dir}monitor_${num}_uni${uni}_t${utea}_b${ufea}__rtc${rtc}_round${round}"

            # db_bench 실행 + PID 확보
            bash -c "$cmd" >> "$log_file" 2>&1 &
            bench_pid=$!

            # 모니터링 시작
            start_monitors "$bench_pid" "$monitor_prefix" "$bench_file" "sdb"

            # 벤치마크 끝날 때까지 기다리면서 time -v로 리소스 기록
            /usr/bin/time -v -o "$tmp_time" tail --pid="$bench_pid" -f /dev/null


            # 모니터링 중단
            stop_monitors "$monitor_prefix"

            end_time=$(date +%s)
            elapsed=$(( end_time - start_time ))

            cpu_percent=$(awk -F': *' '/Percent of CPU this job got/ {gsub("%","",$2); print $2}' "$tmp_time")
            user_sec=$(awk -F': *' '/User time \(seconds\)/ {print $2}' "$tmp_time")
            sys_sec=$(awk -F': *' '/System time \(seconds\)/ {print $2}' "$tmp_time")
            max_rss=$(awk -F': *' '/Maximum resident set size/ {print $2}' "$tmp_time")

            [ -z "$cpu_percent" ] && cpu_percent="0"
            [ -z "$user_sec" ] && user_sec="0"
            [ -z "$sys_sec" ] && sys_sec="0"
            [ -z "$max_rss" ] && max_rss="0"

            echo "${elapsed},${rtc},${uni},${num},${thread},${round},${cpu_percent},${user_sec},${sys_sec},${max_rss}" >> "$summary_log"
            rm -f "$tmp_time"
          done
        done
      done
    done
  done
done
