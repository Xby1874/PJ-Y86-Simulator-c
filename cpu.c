#include "cpu_common.h"

/* 每个阶段通过 CPU 结构体中的暂存值传递数据。请补全以下六个阶段。 */

/*
 * Fetch:
 *   读取指令字节，校验指令/功能码/寄存器编码，读取寄存器字节和 8 字节常数，
 *   并计算顺序下一条指令地址 valP。
 */
void fetch(CPU *cpu)
{
    uint64_t byte0 = read_mem(cpu, cpu->pc, 1);
    if (cpu->stat != AOK) return;
    cpu->icode = (int)(byte0 >> 4);
    cpu->ifun = (int)(byte0 & 15);

    int need_reg = 0, need_valC = 0;
    int max_ifun = 0;

    switch (cpu->icode) {
    case I_HALT:
        /* halt 之后不再执行后续阶段，但仍需校验其编码。 */
        if (cpu->ifun != 0) { cpu->stat = INS; return; }
        cpu->stat = HLT;
        return;
    case I_NOP:
        if (cpu->ifun != 0) { cpu->stat = INS; return; }
        break;
    case I_RRMOVQ:
        /* ifun 0 为 rrmovq，1~6 为 cmovXX */
        max_ifun = 6;
        need_reg = 1;
        break;
    case I_IRMOVQ:
    case I_RMMOVQ:
    case I_MRMOVQ:
        if (cpu->ifun != 0) { cpu->stat = INS; return; }
        need_reg = 1;
        need_valC = 1;
        break;
    case I_ALU:
        /* 0 addq, 1 subq, 2 andq, 3 xorq */
        max_ifun = 3;
        need_reg = 1;
        break;
    case I_JMP:
        /* ifun 0~6 对应 jmp/je/jne/jle/jl/jge/jg */
        max_ifun = 6;
        need_valC = 1;
        break;
    case I_CALL:
        if (cpu->ifun != 0) { cpu->stat = INS; return; }
        need_valC = 1;
        break;
    case I_RET:
        if (cpu->ifun != 0) { cpu->stat = INS; return; }
        break;
    case I_PUSHQ:
    case I_POPQ:
        if (cpu->ifun != 0) { cpu->stat = INS; return; }
        need_reg = 1;
        break;
    default:
        cpu->stat = INS;
        return;
    }

    if (cpu->icode == I_RRMOVQ || cpu->icode == I_ALU || cpu->icode == I_JMP) {
        if (cpu->ifun > max_ifun) { cpu->stat = INS; return; }
    }

    uint64_t next = cpu->pc + 1;
    cpu->rA = RNONE;
    cpu->rB = RNONE;
    cpu->valC = 0;

    if (need_reg) {
        uint64_t regs = read_mem(cpu, next, 1);
        if (cpu->stat != AOK) return;
        next += 1;
        cpu->rA = (int)(regs >> 4);
        cpu->rB = (int)(regs & 15);

        /*
         * 校验寄存器编码：
         *   irmovq 不使用 rA，要求 rA 为 RNONE；rB 为目的寄存器。
         *   pushq/popq 不使用 rB，要求 rB 为 RNONE；rA 为被压/弹出的寄存器。
         *   其余带寄存器字节的指令要求 rA、rB 均为真实寄存器。
         */
        int rA_used = (cpu->icode != I_IRMOVQ);
        int rB_used = (cpu->icode != I_PUSHQ && cpu->icode != I_POPQ);
        int rA_ok = rA_used ? (cpu->rA >= 0 && cpu->rA < RNONE)
                            : (cpu->rA == RNONE);
        int rB_ok = rB_used ? (cpu->rB >= 0 && cpu->rB < RNONE)
                            : (cpu->rB == RNONE);
        if (!rA_ok || !rB_ok) { cpu->stat = INS; return; }
    }

    if (need_valC) {
        cpu->valC = read_mem(cpu, next, 8);
        if (cpu->stat != AOK) return;
        next += 8;
    }

    cpu->valP = next;
}

/*
 * Decode:
 *   根据 icode 确定源寄存器 srcA/srcB，并把寄存器值读入 valA/valB。
 *   栈相关指令隐式使用 %rsp。
 */
void decode(CPU *cpu)
{
    int srcA = RNONE;
    int srcB = RNONE;

    switch (cpu->icode) {
    case I_RRMOVQ:
        srcA = cpu->rA;
        break;
    case I_RMMOVQ:
    case I_ALU:
        srcA = cpu->rA;
        srcB = cpu->rB;
        break;
    case I_MRMOVQ:
        srcB = cpu->rB;
        break;
    case I_PUSHQ:
        srcA = cpu->rA;
        srcB = RSP;
        break;
    case I_CALL:
        srcB = RSP;
        break;
    case I_POPQ:
    case I_RET:
        srcA = RSP;
        srcB = RSP;
        break;
    default:
        break;
    }

    cpu->valA = (srcA == RNONE) ? 0 : cpu->reg[srcA];
    cpu->valB = (srcB == RNONE) ? 0 : cpu->reg[srcB];
}

/* 执行 OPq 的算术逻辑运算并更新条件码。 */
static void execute_alu(CPU *cpu)
{
    const uint64_t sign_bit = UINT64_C(1) << 63;
    const uint64_t a = cpu->valA;
    const uint64_t b = cpu->valB;
    uint64_t result = 0;

    cpu->of = 0;
    switch (cpu->ifun) {
    case 0: /* addq: a + b */
        result = b + a;
        cpu->of = (((a ^ b) & sign_bit) == 0) &&
                  (((b ^ result) & sign_bit) != 0);
        break;
    case 1: /* subq: b - a */
        result = b - a;
        cpu->of = (((a ^ b) & sign_bit) != 0) &&
                  (((b ^ result) & sign_bit) != 0);
        break;
    case 2: /* andq */
        result = b & a;
        break;
    case 3: /* xorq */
        result = b ^ a;
        break;
    default:
        break;
    }

    cpu->valE = result;
    cpu->zf = (result == 0);
    cpu->sf = ((result & sign_bit) != 0);
}

/*
 * Execute:
 *   选择 ALU 输入并计算 valE；OPq 更新条件码；条件传送/跳转计算 cnd。
 */
void execute(CPU *cpu)
{
    cpu->valE = 0;
    cpu->cnd = 0;

    switch (cpu->icode) {
    case I_RRMOVQ:
        cpu->valE = cpu->valA;
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_IRMOVQ:
        cpu->valE = cpu->valC;
        break;
    case I_RMMOVQ:
    case I_MRMOVQ:
        cpu->valE = cpu->valB + cpu->valC;
        break;
    case I_ALU:
        execute_alu(cpu);
        break;
    case I_JMP:
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_PUSHQ:
    case I_CALL:
        cpu->valE = cpu->valB - UINT64_C(8);
        break;
    case I_POPQ:
    case I_RET:
        cpu->valE = cpu->valB + UINT64_C(8);
        break;
    default:
        break;
    }
}

/*
 * Memory:
 *   rm/push/call 写内存；mr/pop/ret 读内存。
 *   pushq 写 valA（旧值），call 写 valP；popq/ret 从 valA（旧 rsp）读取。
 */
void memory_stage(CPU *cpu)
{
    cpu->valM = 0;

    switch (cpu->icode) {
    case I_RMMOVQ:
    case I_PUSHQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;
    case I_CALL:
        write_mem(cpu, cpu->valE, 8, cpu->valP);
        break;
    case I_MRMOVQ:
        cpu->valM = read_mem(cpu, cpu->valE, 8);
        break;
    case I_POPQ:
    case I_RET:
        cpu->valM = read_mem(cpu, cpu->valA, 8);
        break;
    default:
        break;
    }
}

/*
 * Write back:
 *   先写 valE 到 dstE，再写 valM 到 dstM，因此 popq %rsp 时 valM 覆盖 valE。
 */
void write_back(CPU *cpu)
{
    int dstE = RNONE;
    int dstM = RNONE;

    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->cnd) dstE = cpu->rB;
        break;
    case I_IRMOVQ:
    case I_ALU:
        dstE = cpu->rB;
        break;
    case I_MRMOVQ:
        dstM = cpu->rA;
        break;
    case I_POPQ:
        dstM = cpu->rA;
        dstE = RSP;
        break;
    case I_PUSHQ:
    case I_CALL:
    case I_RET:
        dstE = RSP;
        break;
    default:
        break;
    }

    if (dstE != RNONE) cpu->reg[dstE] = cpu->valE;
    if (dstM != RNONE) cpu->reg[dstM] = cpu->valM;
}

/*
 * Update PC:
 *   call 跳转到 valC；条件跳转在 cnd 为真时跳转到 valC；ret 跳转到 valM；
 *   其余指令顺序执行到 valP。
 */
void update_pc(CPU *cpu)
{
    if (cpu->icode == I_CALL || (cpu->icode == I_JMP && cpu->cnd))
        cpu->pc = cpu->valC;
    else if (cpu->icode == I_RET)
        cpu->pc = cpu->valM;
    else
        cpu->pc = cpu->valP;
}
