[캐시를 추가한 MIPS cpu 파이프라인 에뮬레이터]
캐시 크기:256byte
캐시 형태:2-way set assoicate
캐시 라인수 : 4
캐시 라인 당 크기 : 64바이트
캐시 내부 요소 : valid,dirty,tag,data(offset으로 찾기),last_used
쓰기 정책: write-back형태로 사용
걸리는 시간 비교: 메모리의 경우 1000 latency,캐시의 경우 1 latency가 걸리도록 설정
ㄴ 캐시 없는 버전: hw3_main
ㄴ 캐시 있는 버전: hw4_main

dirty = 1 : 캐시에서 값이 변경되었지만 메모리에 아직 반영되지 않음
dirty = 0 : 캐시의 데이터와 메모리의 데이터가 동일함


<실행방법>