#!/bin/bash

# 프로젝트 루트 디렉터리
PROJECT_ROOT="/home/eros/forRTC/adoc"

# db_bench 실행 파일 경로
DB_BENCH_EXEC="$PROJECT_ROOT/db_bench"

# 워크로드 파일이 있는 디렉터리
WORKLOAD_DIR="$PROJECT_ROOT/ycsb_workload"

# 결과를 저장할 디렉터리
RESULTS_DIR="$PROJECT_ROOT/ycsb_results"
mkdir -p "$RESULTS_DIR"

# 실행할 워크로드 목록
WORKLOADS="workloada workloadb workloadc workloadd workloade workloadf"

# 공통 db_bench 옵션
DB_BENCH_OPTIONS="--benchmarks=ycsb_load,ycsb_run --statistics --histogram --key_size=24 --value_size=1000"

# RTC 사용 여부 옵션
USE_RTC_OPTIONS="true false"

# 각 워크로드를 순회하며 벤치마크 실행
for WL in $WORKLOADS; do
  for USE_RTC in $USE_RTC_OPTIONS; do
    WORKLOAD_FILE="$WORKLOAD_DIR/$WL"
    
    if [ "$USE_RTC" = "true" ]; then
      OUTPUT_FILE="$RESULTS_DIR/${WL}_rtc_on_output.txt"
      RTC_PARAM="--is_rtc=true"
    else
      OUTPUT_FILE="$RESULTS_DIR/${WL}_rtc_off_output.txt"
      RTC_PARAM="--is_rtc=false"
    fi

    echo "=================================================="
    echo "YCSB 워크로드 실행 중: $WL (use_rtc: $USE_RTC)"
    echo "=================================================="

    # 워크로드 파일 존재 여부 확인
    if [ ! -f "$WORKLOAD_FILE" ]; then
      echo "오류: 워크로드 파일을 찾을 수 없습니다: $WORKLOAD_FILE"
      continue
    fi

    # 전체 명령어 구성
    COMMAND="$DB_BENCH_EXEC $DB_BENCH_OPTIONS $RTC_PARAM --ycsb_workload=$WORKLOAD_FILE"

    echo "실행 명령어: $COMMAND"
    echo "결과 저장 위치: $OUTPUT_FILE"

    # 명령어 실행 및 결과 저장
    $COMMAND > "$OUTPUT_FILE" 2>&1

    echo "$WL (use_rtc: $USE_RTC) 실행 완료."
    echo "=================================================="
    echo ""
  done
done

echo "모든 YCSB 워크로드 실행이 완료되었습니다."
echo "결과는 $RESULTS_DIR 디렉터리에 저장되었습니다."