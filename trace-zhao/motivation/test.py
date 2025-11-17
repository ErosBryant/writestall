import pandas as pd
import matplotlib.pyplot as plt

# === 读取 CSV 文件 ===
df = pd.read_csv("/home/eros/forRTC/new-middle/adoc/400000000m-27-14-58/report.csv")
df = pd.read_csv("/home/eros/forRTC/new-middle/adoc/*200M-24-16-47-adoc/report.csv")
df= pd.read_csv("/home/eros/forRTC/new-middle/adoc-evaluation/*200000000-14-17-17/out_200000000_uni_adoc1_rtc0_thread2_round1.log.r.csv")


df = pd.read_csv("/home/eros/forRTC/new-middle/adoc-evaluation/*200000000-10-13-18/out_200000000_uni_t1_b1_rtc0_thread2_round1.log.r.csv")

df = pd.read_csv("/home/eros/forRTC/new-middle/adoc-evaluation/drism/*200000000-15-12-36/out_200000000_uni_drism1_rtc0_thread2_round1.log.r.csv")

df = pd.read_csv("/home/eros/forRTC/new-middle/oadoc-evaluation/200000000-16-10-49/out_200000000_uni1oadoc1_rtc0_thread2_round1.log.r.csv")


# 删除空行

df = df.dropna(subset=["secs_elapsed", "interval_qps"])

# === 固定时间范围 ===
x_min, x_max = 0, 1200  # 秒
x_min, x_max = 0, 15000  # 秒
df_range = df[(df["secs_elapsed"] >= x_min) & (df["secs_elapsed"] <= x_max)]

# === 计算总请求量 ===
delta_t = 1
total_requests = (df_range["interval_qps"] * delta_t).sum()
avg_qps = total_requests / (x_max - x_min)

# === 计算每步平均值（累计平均） ===
df_range = df_range.copy()
df_range["running_avg"] = df_range["interval_qps"].expanding().mean()

# === interval_qps ≤ 10000 的数量 ===
low_qps_count = (df_range["interval_qps"] <= 1000).sum()
print(f"Count of interval_qps ≤ 10000: {low_qps_count}")


print(f"Time range: {x_min}–{x_max} sec")
print(f"Total requests: {total_requests:,.0f}")
print(f"Average QPS: {avg_qps:,.2f}")

# === 画图 ===
plt.figure(figsize=(4, 3))
plt.plot(df_range["secs_elapsed"], df_range["interval_qps"],
         label="Interval QPS", linewidth=1, alpha=1)
plt.plot(df_range["secs_elapsed"], df_range["running_avg"],
         label="Running Avg QPS", color="orange", linewidth=2.0)


plt.title(f"Interval QPS with Running Average (0–3600 sec)\n"
          f"Total Req = {total_requests:,.0f},  Avg = {avg_qps:,.2f}/s")
plt.xlabel("secs_elapsed")
plt.ylabel("QPS")
plt.grid(True, linestyle='--', alpha=0.6)
plt.legend()
plt.xlim(x_min, x_max)
plt.tight_layout()
plt.show()