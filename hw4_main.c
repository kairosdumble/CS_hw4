//CACHE VERSION
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>

#define CACHE_LINE_SIZE 64 // bytes
#define CACHE_TOTAL_SIZE 256 // bytes
#define CACHE_LINE_COUNT 4
#define CACHE_SET_COUNT 2
#define CACHE_LINE_IN_SET_COUNT (CACHE_LINE_COUNT/ CACHE_SET_COUNT)
#define MEM_LATENCY 1000
#define CACHE_LATENCY 1

int Memory[0x400000]; // 16MB
int regs[32] = {0};
int clock;
int branch_taken = 0;
int branch_target;
unsigned int pc;

int memory_access_cycles = 0;
int global_timer = 0;
int branch_count =0;

struct datapath {
    int opcode, rs, rt, rd, func;
    int s_imm;
    int z_imm;
    int shamt;
    int bAddr, jmp;
    int DesReg;
};

struct control {
    int AluSrc;
    int RegWrite;
    int UseRs;
    int UseRt;
};

struct ifid_ {
    int valid;
    int pc;
    int inst;
};

struct idex_ {
    int valid;
    int pc;
    int inst;
    struct datapath d;
    struct control c;
};

struct exmem_ {
    int valid;
    int pc;
    int inst;
    int alu_result;
    struct datapath d;
    struct control c;
};

struct memwb_ {
    int valid;
    int pc;
    int inst;
    int mem_data;
    int alu_result;
    struct control c;
    struct datapath d;
};

struct cachelines_{
    int valid;
    int dirty;
    unsigned int tag;
    unsigned int data[CACHE_LINE_SIZE];
    int last_used;
};

struct cacheSet_{
    struct cachelines_ cache_line[2];
};

struct ifid_ ifid[2];
struct idex_ idex[2];
struct exmem_ exmem[2];
struct memwb_ memwb[2];
struct cacheSet_ cacheSet[2];

void flush_pipeline_latches() {
    memcpy(&ifid[1], &ifid[0], sizeof(struct ifid_));
    memcpy(&idex[1], &idex[0], sizeof(struct idex_));
    memcpy(&exmem[1], &exmem[0], sizeof(struct exmem_));
    memcpy(&memwb[1], &memwb[0], sizeof(struct memwb_));
}

void fetch(FILE * wfp) {
    if (branch_taken) {
        pc = branch_target;
        branch_taken = 0;
    }
    if (pc == 0xffffffff) {
        fprintf(wfp,"\n=============================\n");
        fprintf(wfp,"global_timer: %d\n",global_timer);
        fprintf(wfp,"total cycles: %d\n",clock);
        fprintf(wfp,"number of branches: %d\n",branch_count);
        fprintf(wfp,"pc = 0x%x 결과 = %d (10진수), 0x%x (16진수)\n", exmem[1].pc, regs[2], regs[2]);

        fclose(wfp);
        exit(0);
    }

    ifid[0].valid = 1;
    ifid[0].pc = pc;
    ifid[0].inst =  Memory[pc / 4];

    fprintf(wfp,"[이전까지의 clock:%d]\n[fetch    | pc = 0x%x] instruction = 0x%x sp = 0x%x\n", clock, ifid[0].pc, ifid[0].inst, regs[29]);

    pc += 4;
    clock++;
}

void decode(FILE * wfp) {
    idex[0].valid = ifid[1].valid;
    if (!idex[0].valid) return;

    idex[0].inst = ifid[1].inst;
    idex[0].pc = ifid[1].pc;

    idex[0].d.opcode = (idex[0].inst >> 26) & 0x3f;
    idex[0].d.rs = (idex[0].inst >> 21) & 0x1f;
    idex[0].d.rt = (idex[0].inst >> 16) & 0x1f;
    idex[0].d.rd = (idex[0].inst >> 11) & 0x1f;
    idex[0].d.shamt = (idex[0].inst >> 6) & 0x1f;
    idex[0].d.func = idex[0].inst & 0x3f;

    unsigned int imm = idex[0].inst & 0xffff;
    idex[0].d.s_imm = (imm & 0x8000) ? (0xffff0000 | imm) : imm;
    idex[0].d.z_imm = imm & 0xffff;
    idex[0].d.bAddr = idex[0].pc + 4 + (idex[0].d.s_imm << 2);
    idex[0].d.jmp = ((idex[0].inst & 0x03ffffff) << 2) | (idex[0].pc & 0xf0000000);
    idex[0].d.DesReg = (idex[0].d.opcode == 0) ? idex[0].d.rd : idex[0].d.rt;
    idex[0].c.AluSrc = (idex[0].d.opcode != 0);
    idex[0].c.RegWrite = !(idex[0].d.opcode == 0x2b || idex[0].d.opcode == 0x04 || idex[0].d.opcode == 0x05 || idex[0].d.opcode == 0x02);

    idex[0].c.UseRs = idex[0].d.rs;
    idex[0].c.UseRt = idex[0].d.rt;

    clock++;
    fprintf(wfp, "[decode   | pc = 0x%x] opcode: 0x%x rs: %d rt: %d rd: %d s_imm: 0x%x, fun =0x%x\n",
        idex[0].pc, idex[0].d.opcode, idex[0].d.rs, idex[0].d.rt, idex[0].d.rd, idex[0].d.s_imm, idex[0].d.func);
}

void execute(FILE * wfp) {
    exmem[0].valid = idex[1].valid;
    if (!exmem[0].valid) return;

    exmem[0].d = idex[1].d;
    exmem[0].c = idex[1].c;
    exmem[0].pc = idex[1].pc;
    exmem[0].inst = idex[1].inst;
    unsigned int func =exmem[0].d.func;

    // 데이터 의존성문제로 인해 (memory단계를 건너뛰는데 바로 다음 명령어가 같은 레지스터에 접근할 경우 문제 발생)바로wb
    switch(exmem[0].d.opcode){
        //R type
        case 0:
            if(func == 0){ //sll(nop)
                exmem[0].alu_result = regs[exmem[0].d.rt] << exmem[0].d.shamt ;
                fprintf(wfp,"[execute  | pc = 0x%x] sll(nop)\n", exmem[0].pc);
            } else if (func ==0x08){ //Jr(끝)
                fprintf(wfp,"[execute  | pc = 0x%x]",exmem[0].pc);
                exmem[0].pc =regs[exmem[0].d.rs];
                if(regs[exmem[0].d.rs] ==0xffffffff){ exmem[0].valid = 0;}
                branch_taken = 1;
                branch_target =regs[exmem[0].d.rs];
                fprintf(wfp," jr :0x%x로 이동\n", exmem[0].pc);
            } else if(func ==0x21){//addu
                exmem[0].alu_result = regs[exmem[0].d.rs] + regs[exmem[0].d.rt];
                fprintf(wfp,"[execute  | pc = 0x%x] addu : alu_result : %d(0x%x)\n",exmem[0].pc,exmem[0].alu_result,exmem[0].alu_result);
            } else if(func ==0x23){//subu
                exmem[0].alu_result = regs[exmem[0].d.rs] - regs[exmem[0].d.rt];
                fprintf(wfp,"[execute  | pc = 0x%x] subu : alu_result : %d(0x%x)\n",exmem[0].pc,exmem[0].alu_result,exmem[0].alu_result);
            } else if(func == 0x25){ //or(move)
                exmem[0].alu_result = regs[exmem[0].d.rs] | regs[exmem[0].d.rt];
                fprintf(wfp,"[execute  | pc = 0x%x] or(move)\n", exmem[0].pc);
            } else if (func == 0x2a){ //slt
                exmem[0].alu_result= (regs[exmem[0].d.rs] < regs[exmem[0].d.rt]) ? 1 : 0 ;
                fprintf(wfp,"[execute  | pc = 0x%x] slt : alu_result = %d\n", exmem[0].pc,exmem[0].alu_result);
            }
            break;
        case 0x4:
        case 0x5: //beq & bne
            exmem[0].alu_result = regs[exmem[0].d.rs] - regs[exmem[0].d.rt];
            fprintf(wfp,"[execute  | pc = 0x%x] br: v1 = %d, v2 = %d, alu_result = %d\n",
                exmem[0].pc,regs[exmem[0].d.rs], regs[exmem[0].d.rt], exmem[0].alu_result);
            branch_count++;
            if ((exmem[0].d.opcode ==0x4 && !exmem[0].alu_result) //beq
            || (exmem[0].d.opcode ==0x5 && exmem[0].alu_result)){ //bne
                branch_taken = 1;
                branch_target = exmem[0].d.bAddr;
                fprintf(wfp,"                       0x%x로 이동\n", branch_target);
            }else{
                branch_taken =0;
            }
            break;
        //I type
        case 0x8 :
        case 0x9 : //addi, addiu
            exmem[0].alu_result = regs[exmem[0].d.rs] + exmem[0].d.s_imm;
            fprintf(wfp,"[execute  | pc = 0x%x] addi/addiu : alu_result:%d(0x%x)\n", exmem[0].pc,exmem[0].alu_result,exmem[0].alu_result);
            break;
        case 0xa: //slti
            exmem[0].alu_result = (regs[exmem[0].d.rs] < exmem[0].d.s_imm) ? 1 : 0 ;
            fprintf(wfp,"[execute  | pc = 0x%x] slti :alu_result : %d\n", exmem[0].pc,exmem[0].alu_result);
            break;
        case 0xd: //ori
            exmem[0].alu_result =regs[exmem[0].d.rs] | exmem[0].d.z_imm;
            fprintf(wfp,"[execute  | pc = 0x%x] ori \n", exmem[0].pc);
            break;
        case 0xf: //lui
            regs[exmem[0].d.rt] = exmem[0].d.z_imm << 16;
            fprintf(wfp,"[execute  | pc = 0x%x] lui \n", exmem[0].pc);
            break;
        case 0x23: //lw
            exmem[0].alu_result = regs[exmem[0].d.rs] + exmem[0].d.s_imm;
            fprintf(wfp,"[execute  | pc = 0x%x] lw : Memory[0x%x]에서 값 불러올 예정\n",
                exmem[0].pc, exmem[0].alu_result);
            break;
        case 0x2b: //sw
            exmem[0].alu_result = regs[exmem[0].d.rs] + exmem[0].d.s_imm;
            fprintf(wfp,"[execute  | pc = 0x%x] sw : regs[%d]값인 %d(0x%x)를 저장 예정\n",
                exmem[0].pc,exmem[0].d.rt, regs[exmem[0].d.rt], regs[exmem[0].d.rt]);
            break;

        //J type
        case 0x2: //J
            branch_taken = 1;
            branch_target = exmem[0].d.jmp;
            exmem[0].valid = 0;
            fprintf(wfp,"[execute  | pc = 0x%x] J 계속 pc읽어감\n", exmem[0].pc);
            break;
        case 0x3: //Jal
            branch_taken = 1;
            branch_target = exmem[0].d.jmp;
            regs[31] = exmem[0].pc + 8; //delay slot으로인해 (nop) +8로 설정
            exmem[0].valid = 0;
            fprintf(wfp,"[execute  | pc = 0x%x] jal: 0x%x로 리턴주소 저장 후 0x%x로이동\n", exmem[0].pc,regs[31],exmem[0].d.jmp);
            break;
        default:
            fprintf(wfp,"[excute   | pc =0x%x] 존재하지 않는 명령어 입니다.\n",exmem[0].pc);
            break;
    }
    clock++;
}

void memory_writeback(FILE * wfp) {
    memwb[0].valid = exmem[1].valid;
    if (!memwb[0].valid) return;

    memwb[0].pc = exmem[1].pc;
    memwb[0].inst = exmem[1].inst;
    memwb[0].alu_result = exmem[1].alu_result;
    memwb[0].d.DesReg= exmem[1].d.DesReg;
    memwb[0].c = exmem[1].c;
    memwb[0].d = exmem[1].d;
    int address = memwb[0].alu_result / 4; //4바이트(32비트)
    unsigned int tag = address >> 7;
    int index = (address >>6) & 0x1;
    int offset = address & 0x3f;
    int hit = 0; //hit = 1이면 캐시에서 데이터를 찾은것, 아니면 miss값 0
    int victim = (cacheSet[index].cache_line[0].last_used < cacheSet[index].cache_line[1].last_used) ? 0 : 1;


    if (memwb[0].d.opcode == 0x2b) { //sw
        //write-hit 처리
        for(int i =0;i<CACHE_LINE_IN_SET_COUNT;i++){
            if(cacheSet[index].cache_line[i].valid == 1 && cacheSet[index].cache_line[i].tag == tag){
                cacheSet[index].cache_line[i].last_used = global_timer;
                cacheSet[index].cache_line[i].data[offset] = regs[memwb[0].d.rt];
                cacheSet[index].cache_line[i].dirty =1; // 저장공간이 있으면
                hit = 1;
                global_timer += CACHE_LATENCY;
                fprintf(wfp,"cache hit!!!\n");
                fprintf(wfp,"[Store    | pc = 0x%x] CacheSet[%d].cache_line[%d].data[%d] = %d(0x%x)\n",
                memwb[0].pc, index, i, offset, regs[memwb[0].d.rt]);
                break;
            }
        }
        //write-miss 처리 + LRU +_write back
        if(!hit) {
            // dirty면 Write-Back
            if (cacheSet[index].cache_line[victim].valid && cacheSet[index].cache_line[victim].dirty) {
                unsigned int evict_addr = (cacheSet[index].cache_line[victim].tag << 1) | index;
                for (int i = 0; i < CACHE_LINE_SIZE; i++) {
                    Memory[evict_addr * CACHE_LINE_SIZE + i] = cacheSet[index].cache_line[victim].data[i];
                }
            }

            // 새 데이터 저장
            cacheSet[index].cache_line[victim].valid = 1;
            cacheSet[index].cache_line[victim].dirty = 1;
            cacheSet[index].cache_line[victim].tag = tag;
            for (int i = 0; i < CACHE_LINE_SIZE; i++) {
                cacheSet[index].cache_line[victim].data[i] = Memory[(address / 4 / CACHE_LINE_SIZE) * CACHE_LINE_SIZE + i];
            }
            cacheSet[index].cache_line[victim].data[offset] = regs[memwb[0].d.rt]; // 쓰기
            cacheSet[index].cache_line[victim].last_used = global_timer;
            //Memory[address] = regs[memwb[0].d.rt];
            global_timer += MEM_LATENCY;
            fprintf(wfp,"cache miss...\n");
            fprintf(wfp,"[Store    | pc = 0x%x] Memory[0x%x] = %d(0x%x)\n",
            memwb[0].pc, address, Memory[address],Memory[address]);
        }
        clock++;
        memory_access_cycles++;
    }

    else if (memwb[0].d.opcode == 0x23) {//lw (memory -> writeback은 이거 밖에 없음)
        // Write-Back (dirty일 경우만)
        //캐시 Hit
        for(int i =0;i<CACHE_LINE_IN_SET_COUNT;i++){
            if(cacheSet[index].cache_line[i].valid && cacheSet[index].cache_line[i].tag == tag){
                memwb[0].mem_data = cacheSet[index].cache_line[i].data[offset];
                hit = 1;
                global_timer += CACHE_LATENCY;
                fprintf(wfp,"cache hit!!!\n");
                fprintf(wfp,"[Load     | pc = 0x%x] cacheSet[%d].cacheline[%d].data[%d] = %d\n",
                    memwb[0].pc, index,i,offset,cacheSet[index].cache_line[i].data[offset]);
                break;
            }
        }
        if(!hit) {
            // Write-Back (dirty일 경우만)
            if (cacheSet[index].cache_line[victim].valid && cacheSet[index].cache_line[victim].dirty) {
                unsigned int evict_addr = (cacheSet[index].cache_line[victim].tag << 1) | index;
                for (int i = 0; i < CACHE_LINE_SIZE; i++) {
                    Memory[evict_addr * CACHE_LINE_SIZE + i] = cacheSet[index].cache_line[victim].data[i];
                }
            }

            // 새 데이터 로딩
            unsigned int base_block = (address / CACHE_LINE_SIZE) * CACHE_LINE_SIZE;
            for (int i = 0; i < CACHE_LINE_SIZE; i++) {
                cacheSet[index].cache_line[victim].data[i] = Memory[base_block + i];
            }

            cacheSet[index].cache_line[victim].valid = 1;
            cacheSet[index].cache_line[victim].dirty = 0; // Load니까 dirty는 아님
            cacheSet[index].cache_line[victim].tag = tag;
            cacheSet[index].cache_line[victim].last_used = global_timer;
            memwb[0].mem_data = cacheSet[index].cache_line[victim].data[offset]; // 수정됨
            //memwb[0].mem_data = Memory[address]; //메모리 주소는 memwb[0].alu_result / 4
            global_timer += MEM_LATENCY;
            fprintf(wfp,"cache miss...\n");
            fprintf(wfp,"[Load     | pc = 0x%x] regs[%d] = %d\n",
                memwb[0].pc, memwb[0].d.DesReg, memwb[0].mem_data);
        }
        memory_access_cycles++;
        clock++;

        //write back
        regs[memwb[0].d.DesReg] = memwb[0].mem_data;
        clock++;
        fprintf(wfp,"[writeback| pc = 0x%x] regs[%d] = 0x%x\n",
            memwb[0].pc, memwb[0].d.DesReg, regs[memwb[0].d.DesReg]);
    }

    else {
        if(memwb[0].d.DesReg !=0) { //그외 바로 Writeback
            regs[memwb[0].d.DesReg] = memwb[0].alu_result;
            clock++;
            fprintf(wfp,"[writeback| pc = 0x%x] regs[%d] = 0x%x\n", memwb[0].pc, memwb[0].d.DesReg, regs[memwb[0].d.DesReg]);
        }
    }
}

int main() {
    regs[31] = 0xffffffff; //ra
    regs[29] = 0x1000000; //sp
    clock = 0;
    pc =0;

    // 명령어 데이터 불러오기
    FILE *fp = fopen("example/simple2.bin", "rb");
    if (!fp) {
        printf("file open error!!!\n");
        exit(0);
    }
    int temp_data;
    for (int i = 0;; i++) {
        int ret = fread(&temp_data, sizeof(int), 1, fp);
        if (ret == 0) break;
        Memory[i] = htonl(temp_data);
    }
    fclose(fp);

    // log파일
    FILE *wfp = fopen("hw4_output/simple2.log", "w");
    if (!wfp) {
        printf("log file error\n");
        return 1;
    }

    fprintf(wfp, "====================== Let's go!! ======================\n");
    while (1) {
        fprintf(wfp,"\n=============================\n");
        memory_writeback(wfp);
        execute(wfp);
        decode(wfp);
        fetch(wfp);
        flush_pipeline_latches();
        if (clock >200000){
            fprintf(wfp, "[경고]너무 많은 사이클 발생\n");
            fclose(wfp);
            exit(1);
        }
    }
    fclose(wfp);
    return 0;
}
