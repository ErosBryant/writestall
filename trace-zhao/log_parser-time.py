import re
import sys
from datetime import datetime, timedelta


def save_graph_to_file(ops_data, events, compaction_events, output_filename="rocksdb_analysis.png"):
    """Generates a graphical chart using matplotlib and saves it to a file."""
    try:
        import matplotlib
        # matplotlib.use('Agg')  # Use a non-interactive backend
        import matplotlib.pyplot as plt
        import matplotlib.dates as mdates
    except ImportError:
        print("Matplotlib not found. Please install it using: pip install matplotlib", file=sys.stderr)
        return

    all_timestamps = list(ops_data.keys()) + [e[0] for e in events] + [ce['start'] for ce in compaction_events] + [ce['end'] for ce in compaction_events]
    if not all_timestamps:
        print("No relevant log entries found to generate a graph.")
        return

    # Prepare data for plotting
    sorted_ops_times = sorted(ops_data.keys())
    ops_values = [ops_data[t] for t in sorted_ops_times]
    kops_values = [v / 1000.0 for v in ops_values]  # Convert to Kops if needed

    # Separate events by type for distinct plotting
    stall_mem = [e[0] for e in events if e[1] == 'STALL_MEMTABLE']
    stall_l0 = [e[0] for e in events if e[1] == 'STALL_L0']
    flushes = [e[0] for e in events if e[1] == 'FLUSH']
    inc_threads_events = [e[0] for e in events if e[1] == 'INC_COMP_THREADS']
    
    compactions_by_level = {}
    for ce in compaction_events:
        level = ce['level']
        if level not in compactions_by_level:
            compactions_by_level[level] = []
        compactions_by_level[level].append((ce['start'], ce['end']))

    fig, ax1 = plt.subplots(figsize=(10, 3))
    plt.rcParams["font.family"] = "serif"

    # --- 그래프 X축의 시간 범위를 설정하는 부분 ---

    # 기본적으로 그래프는 로그의 첫 번째 타임스탬프에서 시작합니다.
    start_time = min(all_timestamps)

    # 특정 시간부터 그래프를 시작하고 싶다면, 아래 주석을 해제하고 시간을 수정하세요.
    # 로그 파일에 있는 실제 시간 형식(YYYY/MM/DD-HH:MM:SS.ffffff)에 맞춰 입력해야 합니다.
    # manual_start_time_str = '2024/01/01-12:00:00.000000'  # <-- 원하는 시작 시간으로 변경
    # try:
    #     start_time = datetime.strptime(manual_start_time_str, '%Y/%m/%d-%H:%M:%S.%f')
    # except NameError:
    #     # manual_start_time_str이 정의되지 않았을 경우를 대비
    #     pass
    # except ValueError:
    #     print(f"경고: 수동으로 입력한 시간 형식이 잘못되었습니다. 로그의 첫 시간부터 시작합니다.", file=sys.stderr)
    #     start_time = min(all_timestamps)


    # 그래프에 표시할 시간의 길이(초 단위)를 설정합니다.
    duration_seconds = 600 # 예: 10분 분량을 보려면 600으로 설정

    end_time = start_time + timedelta(seconds=duration_seconds)

    # X축에 시간 범위를 적용합니다.
    ax1.set_xlim(start_time, end_time)
    ax1.set_ylim(0, 300)

    # Plot OPS data
    color = 'tab:blue'
    ax1.set_xlabel('Time (seconds)', fontsize=16)
    ax1.set_ylabel('Kops/s', color="black", fontsize=16)
    if sorted_ops_times:
        ax1.plot(sorted_ops_times, kops_values, color=color, label='OPS', alpha=1, marker=None, linestyle='-', linewidth=2)
    ax1.tick_params(axis='y', labelcolor="black", labelsize=14)
    ax1.tick_params(axis='x', labelcolor="black", labelsize=14)
    ax1.grid(True, linestyle='--', alpha=0.6)

    # Create a second y-axis for events to avoid overlap
    ax2 = ax1.twinx()
    ax2.set_ylim(0, 10)
    ax2.set_yticks([]) # Hide the y-axis ticks and labels


    # if stall_mem:
    #     ax2.plot(stall_mem, [3.5] * len(stall_mem), 'v', color='magenta', markersize=3, label='Stop stall')
    
    # if stall_l0:
    #     ax2.plot(stall_l0, [3.5] * len(stall_l0), 'v', color='magenta', markersize=3, label='Wait stall')

    # if inc_threads_events:
    #     ax2.plot(inc_threads_events, [2] * len(inc_threads_events), '*', color='orange', markersize=5, label='Inc Comp Threads')

    if flushes:
        ax2.plot(flushes, [2.1] * len(flushes), 'P', color='black', markersize=3, label='Flush')

    # Define colors/markers for compaction levels
    comp_colors = ['red', '#f77f00', 'yellow', 'olive', 'darkseagreen', 'mediumturquoise', 'skyblue']
    
    # --- 보고 싶은 특정 Compaction Level만 선택 ---
    # 리스트가 비어있으면 모든 레벨을 표시합니다. 예: target_levels = []
    # 특정 레벨만 보려면 리스트에 원하는 숫자를 넣으세요. 예: target_levels = [0, 1]
    target_levels = [0]

    sorted_levels = sorted(compactions_by_level.keys())
    
    # Filter levels to plot based on target_levels list
    levels_to_plot = sorted_levels
    if target_levels:
        levels_to_plot = [level for level in sorted_levels if level in target_levels]

    for i, level in enumerate(levels_to_plot):
        level_durations = compactions_by_level.get(level, [])
        if not level_durations:
            continue
        
        y_pos = 0.35 + i * 0.5  # Vertical position for this level
        color = comp_colors[level % len(comp_colors)]
        
        # Plot first duration with a label for the legend
        start_d, end_d = level_durations[0]
        ax2.plot([start_d, end_d], [y_pos, y_pos], color=color, linewidth=2, label=f'Compaction (L{level}-L{level+1})')

        # Plot the rest of the durations without a label
        for j in range(1, len(level_durations)):
            start_d, end_d = level_durations[j]
            ax2.plot([start_d, end_d], [y_pos, y_pos], color=color, linewidth=4)


    # Format the x-axis to show seconds from the start, with 100s intervals
    tick_interval_seconds = 100
    tick_locations = []
    tick_labels = []

    # duration_seconds is defined in the time window section above
    for i in range(0, duration_seconds + 1, tick_interval_seconds):
        tick_locations.append(start_time + timedelta(seconds=i))
        tick_labels.append(str(i))

    ax1.set_xticks(tick_locations)
    ax1.set_xticklabels(tick_labels)

    # Create legends
    lines, labels = ax1.get_legend_handles_labels()
    lines2, labels2 = ax2.get_legend_handles_labels()
    ax2.legend(lines + lines2, labels + labels2, loc='upper left', fontsize=10, framealpha=0.9)
            #    bbox_to_anchor=(1.05, 1))

    # plt.title('RocksDB Performance Analysis: OPS, Stalls, and Compactions', fontsize=16)
    fig.tight_layout()
    # plt.savefig(output_filename)
    plt.show()


def parse_rocksdb_log(log_file_path):
    """
    Parses a RocksDB log file to extract ops, stalls, and compaction events.
    """
    log_pattern = re.compile(r'(\d{4}/\d{2}/\d{2}-\d{2}:\d{2}:\d{2}\.\d{6})')
    ops_pattern = re.compile(r'ops: (\d+)')
    stall_memtable_pattern = re.compile(r'Stopping writes')
    stall_l0_pattern = re.compile(r'Stalling writes')
    flush_pattern = re.compile(r'Flushing memtable|Starting flush')
    inc_threads_pattern = re.compile(r'Increasing compaction threads because of estimated pending compaction bytes')
    
    # --- Single, more flexible patterns for all compactions ---
    job_pattern = re.compile(r'\[JOB (\d+)\]')
    comp_start_pattern = re.compile(r'Compacting \d+@(\d+).* files')
    comp_end_pattern = re.compile(r'Compacted .* files to L\d+')

    ops_data = {}
    events = []
    compaction_events = []
    ongoing_compactions = {}

    # print(f"Parsing log file: {log_file_path}...", file=sys.stderr)

    try:
        with open(log_file_path, 'r') as f:
            for line in f:
                match = log_pattern.search(line)
                if not match:
                    continue

                timestamp_str = match.group(1)
                try:
                    dt_obj = datetime.strptime(timestamp_str, '%Y/%m/%d-%H:%M:%S.%f')
                except ValueError:
                    continue

                # Handle Compaction Durations
                job_match = job_pattern.search(line)
                if job_match:
                    job_id = job_match.group(1)

                    # Check for start event
                    start_match = comp_start_pattern.search(line)
                    if start_match:
                        # The first level mentioned is the source level
                        level = int(start_match.group(1))
                        ongoing_compactions[job_id] = (dt_obj, level)
                        continue

                    # Check for end event
                    end_match = comp_end_pattern.search(line)
                    if end_match:
                        if job_id in ongoing_compactions:
                            start_time, level = ongoing_compactions.pop(job_id)
                            compaction_events.append({'start': start_time, 'end': dt_obj, 'level': level})
                        continue

                # Check for other events
                inc_threads_match = inc_threads_pattern.search(line)
                if inc_threads_match:
                    events.append((dt_obj, 'INC_COMP_THREADS', 'Increasing Compaction Threads because of estimated pending compaction bytes '))
                    continue

                flush_match = flush_pattern.search(line)
                if flush_match:
                    events.append((dt_obj, 'FLUSH', 'Flush'))
                    continue

                stall_mem_match = stall_memtable_pattern.search(line)
                if stall_mem_match:
                    events.append((dt_obj, 'STALL_MEMTABLE', 'Stopping writes (MemTable)'))
                    continue

                stall_l0_match = stall_l0_pattern.search(line)
                if stall_l0_match:
                    events.append((dt_obj, 'STALL_L0', 'Stalling writes (L0 Files)'))
                    continue
                
                # If no event matched, check for ops
                ops_match = ops_pattern.search(line)
                if ops_match:
                    ops_count = int(ops_match.group(1))
                    sec_timestamp = dt_obj.replace(microsecond=0)
                    ops_data[sec_timestamp] = ops_data.get(sec_timestamp, 0) + ops_count
                    
    except FileNotFoundError:
        print(f"Error: Log file not found at {log_file_path}", file=sys.stderr)
        sys.exit(1)

    # print("Parsing complete. Generating graph...", file=sys.stderr)
    save_graph_to_file(ops_data, events, compaction_events)

if __name__ == '__main__':
    # snappy compression 
    # log_file = "/mnt/new1/rocksdb/150000000_uni1_rtc0_thread2_round1/LOG.old.1758105024133975"
    # log_file = "/mnt/new1/rocksdb/150000000_uni1_rtc0_thread2_round1/LOG"
    
    #no compression
    log_file_read ="/mnt/new1/rocksdb/100000000_uni1_rtc0_thread2_round1/LOG"
    log_file = "/mnt/new1/rocksdb/100000000_uni1_rtc0_thread2_round1/LOG.old.1758258577087590"
   
    parse_rocksdb_log(log_file)
    parse_rocksdb_log(log_file_read)