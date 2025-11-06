🔹 Flush 관련 핵심 문구 정리

Flush rate 부족 → 가장 흔한 stall 원인

“Firstly, when the flush rate is not high enough to persist the incoming requests in time, MMO will stop the input. … which is the most common reason for write stalls …”




➡ 플러시 속도가 충분하지 않으면 MMO가 발생 → write stall의 가장 흔한 원인.

Flush job의 bandwidth 부족

“Figure 7(b) shows that flush jobs are being allocated the least bandwidth among the background jobs and thus, the average flush rate monotonically decreases with the number of threads.”




➡ 쓰레드가 많아질수록 flush가 bandwidth 경쟁에서 밀려 성능 저하.

MMO 대응에서 flush 성능 강화 필요

“Upon MMO detection, ADOC increases the flush rate by reducing the number of threads … and increasing the batch size to increase the processing rate.”




➡ ADOC은 MMO가 감지되면 flush 성능 확보를 위해 쓰레드 줄이고 batch size 늘림.

쓰레드 증가 → flush bandwidth 감소 → stall 발생

“… as the number of threads increases, more threads are forced to share the limited bandwidth, resulting in less bandwidth being allocated to the flush threads. This results in the Immutable Memtable not being flushed fast enough, which is the most common reason for write stalls …”




➡ 쓰레드 수가 많아지면 flush job이 bandwidth 부족으로 밀려서 stall 발생.

✅ 정리

ADOC 논문은 flush 성능을 stall 방지와 성능 향상의 핵심 요소로 반복해서 강조합니다.

flush 속도가 충분해야 MMO와 stall 방지 가능.

flush job은 항상 bandwidth 경쟁에서 불리해 성능 병목이 되기 쉬움.

ADOC은 flush 성능 강화를 위해 thread/batch size를 자동 조정.