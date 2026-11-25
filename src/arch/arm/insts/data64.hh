/*
 * Copyright (c) 2011-2013 ARM Limited
 * All rights reserved
 *
 * The license below extends only to copyright in the software and shall
 * not be construed as granting a license to any other intellectual
 * property including but not limited to intellectual property relating
 * to a hardware implementation of the functionality of the software
 * licensed hereunder.  You may use the software subject to the license
 * terms below provided that you ensure that this notice is replicated
 * unmodified and in its entirety in all distributions of the software,
 * modified or unmodified, in source code or in binary form.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met: redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer;
 * redistributions in binary form must reproduce the above copyright
 * notice, this list of conditions and the following disclaimer in the
 * documentation and/or other materials provided with the distribution;
 * neither the name of the copyright holders nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#ifndef __ARCH_ARM_INSTS_DATA64_HH__
#define __ARCH_ARM_INSTS_DATA64_HH__

#include <cstring>
#include <type_traits>
#include <vector>

#include "arch/arm/insts/static_inst.hh"
#include "base/trace.hh"

namespace gem5
{

namespace ArmISA
{

class DataXImmOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1;
    uint64_t imm;

    DataXImmOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
               RegIndex _dest, RegIndex _op1, uint64_t _imm) :
        ArmStaticInst(mnem, _machInst, __opClass),
        dest(_dest), op1(_op1), imm(_imm)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;

  public:
    /** Logical immediate (AND / ANDS / ORR): 'imm' is already the fully
     *  replicated bitmask, exactly what the instruction ANDs / ORs with. */
    std::vector<ImmOperand>
    getImmediates() const override
    {
        if (isAnd() || isOr())
            return {ImmOperand{imm, (size_t)(intWidth / 8)}};
        return {};
    }
};

class DataXImmOnlyOp : public ArmStaticInst
{
  protected:
    RegIndex dest;
    uint64_t imm;

    DataXImmOnlyOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                   RegIndex _dest, uint64_t _imm) :
        ArmStaticInst(mnem, _machInst, __opClass),
        dest(_dest), imm(_imm)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;

  public:
    /** AdvSIMD modified immediate (only BIC / ORR are tagged): 'imm' is
     *  the 64-bit replicated pattern.  Immediates are reported the way the
     *  AND / OR sees them: BIC ANDs with ~imm. */
    std::vector<ImmOperand>
    getImmediates() const override
    {
        if (isAnd())
            return {ImmOperand{~imm, 8}};
        if (isOr())
            return {ImmOperand{imm, 8}};
        return {};
    }
};

class DataXSRegOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1, op2;
    int32_t shiftAmt;
    ArmShiftType shiftType;

    DataXSRegOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                RegIndex _dest, RegIndex _op1, RegIndex _op2,
                int32_t _shiftAmt, ArmShiftType _shiftType) :
        ArmStaticInst(mnem, _machInst, __opClass),
        dest(_dest), op1(_op1), op2(_op2),
        shiftAmt(_shiftAmt), shiftType(_shiftType)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;

    /** Is source slot 'idx' the (shifted) Rm?  The generated code mentions
     *  Op264 before Op164, so with Rn == Rm slot 0 is Rm. */
    bool
    srcIsRm(int idx) const
    {
        return op1 != op2 ? srcSlotIs(idx, op2) : idx == 0;
    }

    /** BIC / BICS / ORN complement the (shifted) Rm. */
    bool
    complementsRm() const
    {
        return std::strncmp(mnemonic, "bic", 3) == 0 ||
               std::strncmp(mnemonic, "orn", 3) == 0;
    }

  public:
    SrcRole
    getSrcRole(int idx) const override
    {
        if (srcIsRm(idx) && complementsRm())
            return SrcRole::InvertedData;
        return SrcRole::Data;
    }

    /** Rm goes through "LSL/LSR/ASR/ROR #shiftAmt" before the AND / OR. */
    PreShift
    getSrcPreShift(int idx) const override
    {
        PreShift ps;
        if (!srcIsRm(idx))
            return ps;
        switch (shiftType) {
          case LSL: ps.kind = ShiftKind::Lsl; break;
          case LSR: ps.kind = ShiftKind::Lsr; break;
          case ASR: ps.kind = ShiftKind::Asr; break;
          case ROR: ps.kind = ShiftKind::Ror; break;
          default: return ps;
        }
        ps.amount = shiftAmt;
        return ps;
    }
};

class DataXERegOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1, op2;
    ArmExtendType extendType;
    int32_t shiftAmt;

    DataXERegOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                RegIndex _dest, RegIndex _op1, RegIndex _op2,
                ArmExtendType _extendType, int32_t _shiftAmt) :
        ArmStaticInst(mnem, _machInst, __opClass),
        dest(_dest), op1(_op1), op2(_op2),
        extendType(_extendType), shiftAmt(_shiftAmt)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;
};

class DataX1RegOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1;

    DataX1RegOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                RegIndex _dest, RegIndex _op1) :
        ArmStaticInst(mnem, _machInst, __opClass), dest(_dest), op1(_op1)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;
};

class DataX1RegImmOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1;
    uint64_t imm;

    DataX1RegImmOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                   RegIndex _dest, RegIndex _op1, uint64_t _imm) :
        ArmStaticInst(mnem, _machInst, __opClass), dest(_dest), op1(_op1),
        imm(_imm)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;

  public:
    /** AdvSIMD shift by immediate (SHL / USHR / SSHR are tagged): 'imm'
     *  is the shift distance. */
    std::vector<ImmOperand>
    getImmediates() const override
    {
        if (isShift())
            return {ImmOperand{imm, 1}};
        return {};
    }
};

class DataX1Reg2ImmOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1;
    uint64_t imm1, imm2;

    /** Count of an UBFM / SBFM that is really "LSL/LSR/ASR #imm". */
    uint8_t bfShiftAmt = 0;

    DataX1Reg2ImmOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                    RegIndex _dest, RegIndex _op1, uint64_t _imm1,
                    uint64_t _imm2) :
        ArmStaticInst(mnem, _machInst, __opClass), dest(_dest), op1(_op1),
        imm1(_imm1), imm2(_imm2)
    {
        // Logical-masking analysis.  AArch64 bitfield-move class
        // (bits 28:23 == 100110), opc 00 = SBFM, 10 = UBFM; imm1 = immr,
        // imm2 = imms.  Only the LSL / LSR / ASR aliases are tagged:
        //   LSR #c : UBFM immr = c,    imms = w-1
        //   ASR #c : SBFM immr = c,    imms = w-1
        //   LSL #c : UBFM immr = w-c,  imms = immr-1  (immr != 0)
        // UBFX, UBFIZ, SXTB, UXTH, ... stay untagged (full credit).
        if (aarch64 && bits(machInst, 28, 23) == 0x26) {
            const unsigned opc = bits(machInst, 30, 29);
            const unsigned w = intWidth;
            if (opc == 0 || opc == 2) {
                if (imm2 == w - 1) {
                    flags[IsLogical] = true;
                    flags[IsShift] = true;
                    bfShiftAmt = imm1;
                } else if (opc == 2 && imm1 != 0 && imm2 + 1 == imm1) {
                    flags[IsLogical] = true;
                    flags[IsShift] = true;
                    bfShiftAmt = w - imm1;
                }
            }
        }
    }

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;

  public:
    std::vector<ImmOperand>
    getImmediates() const override
    {
        if (isShift())
            return {ImmOperand{bfShiftAmt, 1}};
        return {};
    }
};

class DataX2RegOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1, op2;

    DataX2RegOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                RegIndex _dest, RegIndex _op1, RegIndex _op2) :
        ArmStaticInst(mnem, _machInst, __opClass),
        dest(_dest), op1(_op1), op2(_op2)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;

    /** Position of source slot 'idx' among the vector-register sources
     *  (the generated AdvSIMD code lists them Vn, Vm, [Vd]). */
    int
    vecSrcOrdinal(int idx) const
    {
        int n = 0;
        for (int i = 0; i < idx; i++)
            if (srcRegIdx(i).is(VecRegClass))
                n++;
        return n;
    }

  public:
    SrcRole
    getSrcRole(int idx) const override
    {
        if (idx < 0 || idx >= numSrcRegs())
            return SrcRole::Data;

        if (srcRegIdx(idx).is(VecRegClass)) {
            // AdvSIMD, three registers of the same size.  Tagged forms:
            //   AND ORR            Vn, Vm            both data
            //   BIC ORN            Vn, ~Vm
            //   USHL SSHL          Vn data, Vm = per-lane signed count
            if (vecSrcOrdinal(idx) == 1) {
                if (isShift())
                    return SrcRole::ShiftCount;
                if (std::strncmp(mnemonic, "bic", 3) == 0 ||
                    std::strncmp(mnemonic, "orn", 3) == 0)
                    return SrcRole::InvertedData;
            }
            return SrcRole::Data;
        }

        // LSLV / LSRV / ASRV: Op164 (slot 0) is the data, Op264 (slot 1)
        // the shift count.  With Rn == Rm the two slots hold the same
        // register.
        if (isShift()) {
            const bool isRm = (op1 != op2) ? srcSlotIs(idx, op2) : idx == 1;
            if (isRm)
                return SrcRole::ShiftCount;
        }
        return SrcRole::Data;
    }
};

class DataX2RegImmOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1, op2;
    uint64_t imm;

    DataX2RegImmOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                   RegIndex _dest, RegIndex _op1, RegIndex _op2,
                   uint64_t _imm) :
        ArmStaticInst(mnem, _machInst, __opClass),
        dest(_dest), op1(_op1), op2(_op2), imm(_imm)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;
};

class DataX3RegOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1, op2, op3;

    DataX3RegOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                RegIndex _dest, RegIndex _op1, RegIndex _op2,
                RegIndex _op3) :
        ArmStaticInst(mnem, _machInst, __opClass),
        dest(_dest), op1(_op1), op2(_op2), op3(_op3)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;
};

class DataXCondCompImmOp : public ArmStaticInst
{
  protected:
    RegIndex op1;
    uint64_t imm;
    ConditionCode condCode;
    uint8_t defCc;

    DataXCondCompImmOp(const char *mnem, ExtMachInst _machInst,
                      OpClass __opClass, RegIndex _op1, uint64_t _imm,
                      ConditionCode _condCode, uint8_t _defCc) :
        ArmStaticInst(mnem, _machInst, __opClass),
        op1(_op1), imm(_imm), condCode(_condCode), defCc(_defCc)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;
};

class DataXCondCompRegOp : public ArmStaticInst
{
  protected:
    RegIndex op1, op2;
    ConditionCode condCode;
    uint8_t defCc;

    DataXCondCompRegOp(const char *mnem, ExtMachInst _machInst,
                       OpClass __opClass, RegIndex _op1, RegIndex _op2,
                       ConditionCode _condCode, uint8_t _defCc) :
        ArmStaticInst(mnem, _machInst, __opClass),
        op1(_op1), op2(_op2), condCode(_condCode), defCc(_defCc)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;
};

class DataXCondSelOp : public ArmStaticInst
{
  protected:
    RegIndex dest, op1, op2;
    ConditionCode condCode;

    DataXCondSelOp(const char *mnem, ExtMachInst _machInst, OpClass __opClass,
                   RegIndex _dest, RegIndex _op1, RegIndex _op2,
                   ConditionCode _condCode) :
        ArmStaticInst(mnem, _machInst, __opClass),
        dest(_dest), op1(_op1), op2(_op2), condCode(_condCode)
    {}

    std::string generateDisassembly(
            Addr pc, const loader::SymbolTable *symtab) const override;
};

} // namespace ArmISA
} // namespace gem5

#endif //__ARCH_ARM_INSTS_PREDINST_HH__
