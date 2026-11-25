/*
 * Copyright (c) 2016-2018, 2025 Arm Limited
 * All rights reserved
 *
 * The license below extends only to copyright in the software and shall
 * not be construed as granting a license to any other intellectual
 * property including but not limited to intellectual property relating
 * to a hardware implementation of the functionality of the software
 * licensed hereunder. You may use the software subject to the license
 * terms below provided that you ensure that this notice is replicated
 * unmodified and in its entirety in all distributions of the software,
 * modified or unmodified, in source code or in binary form.
 *
 * Copyright (c) 2004-2005 The Regents of The University of Michigan
 * Copyright (c) 2013 Advanced Micro Devices, Inc.
 * All rights reserved.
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

#include "cpu/o3/regfile.hh"
#include "cpu/o3/cpu.hh"
#include "cpu/o3/free_list.hh"
#include "debug/ACEAnalysis.hh"

namespace gem5
{

namespace o3
{

PhysRegFile::RegFileStats::RegFileStats(statistics::Group *parent,
                                        PhysRegFile *_rf)
    : statistics::Group(parent, "regFile"),
      rf(_rf),
      ADD_STAT(totalAceTicks, statistics::units::Tick::get(),
               "Total ACE Ticks"),
      ADD_STAT(totalResidencyTicks, statistics::units::Tick::get(),
               "Total Residency Ticks"),
      ADD_STAT(instTypeAceTicks, statistics::units::Tick::get(),
               "ACE Ticks by Instruction Type"),
      ADD_STAT(numRegs, statistics::units::Count::get(),
               "Number of registers"),
      ADD_STAT(totalAceValue, statistics::units::Count::get(),
               "Total ACE Value"),
      ADD_STAT(numBits, statistics::units::Count::get(),
               "Number of bits"),
      ADD_STAT(AVF, statistics::units::Ratio::get(),
               "Register AVF"),
      ADD_STAT(fddInsts, statistics::units::Count::get(),
               "Committed first-level dynamically dead instructions"),
      ADD_STAT(tddInsts, statistics::units::Count::get(),
               "Committed transitively dead instructions"),
      ADD_STAT(refundedAceValue, statistics::units::Count::get(),
               "ACE bit-ticks removed by dead-instruction analysis"),
      ADD_STAT(AVFNoDead, statistics::units::Ratio::get(),
               "Register AVF before the dead-instruction refund"),
      ADD_STAT(maskSavedAceValue, statistics::units::Count::get(),
               "ACE bit-ticks removed by logical masking"),
      ADD_STAT(AVFNoMask, statistics::units::Ratio::get(),
               "Register AVF with logical masking switched off (exact when "
               "dead-instruction tracking is off)"),
      ADD_STAT(AVFLifetimeOnly, statistics::units::Ratio::get(),
               "Register AVF with neither logical masking nor the "
               "dead-instruction refund"),
      ADD_STAT(maskSavedAnd, statistics::units::Count::get(),
               "ACE bit-ticks removed by masking of AND reads"),
      ADD_STAT(maskSavedOr, statistics::units::Count::get(),
               "ACE bit-ticks removed by masking of OR reads"),
      ADD_STAT(maskSavedShift, statistics::units::Count::get(),
               "ACE bit-ticks removed by masking of shift reads"),
      ADD_STAT(instTypeReads, statistics::units::Count::get(),
               "Register reads by consumer instruction type and register "
               "class"),
      ADD_STAT(instTypeAceValue, statistics::units::Count::get(),
               "ACE bit-ticks credited to reads of each consumer type, after "
               "masking and the dead-instruction refund"),
      ADD_STAT(instTypeMaskedValue, statistics::units::Count::get(),
               "ACE bit-ticks removed by logical masking, by consumer type"),
      ADD_STAT(instTypeDeadValue, statistics::units::Count::get(),
               "ACE bit-ticks refunded by dead-instruction analysis, by "
               "consumer type"),
      ADD_STAT(instTypeCommitted, statistics::units::Count::get(),
               "Committed micro-ops by instruction type"),
      ADD_STAT(maskSavedBranch, statistics::units::Count::get(),
               "ACE bit-ticks removed by masking of branch reads")
{
    const int NumRegClasses = CCRegClass + 1;

    totalAceTicks.init(NumRegClasses);
    totalResidencyTicks.init(NumRegClasses);
    instTypeAceTicks.init(PhysRegId::InstTypeNum, NumRegClasses);
    instTypeReads.init(PhysRegId::InstTypeNum, NumRegClasses);
    instTypeAceValue.init(PhysRegId::InstTypeNum, NumRegClasses);
    instTypeMaskedValue.init(PhysRegId::InstTypeNum, NumRegClasses);
    instTypeDeadValue.init(PhysRegId::InstTypeNum, NumRegClasses);
    instTypeCommitted.init(PhysRegId::InstTypeNum);
    numRegs.init(NumRegClasses);
    totalAceValue.init(NumRegClasses);
    numBits.init(NumRegClasses);
    refundedAceValue.init(NumRegClasses);
    maskSavedAceValue.init(NumRegClasses);
    maskSavedAnd.init(NumRegClasses);
    maskSavedOr.init(NumRegClasses);
    maskSavedShift.init(NumRegClasses);
    maskSavedBranch.init(NumRegClasses);
    const char *reg_names[] = {"Int",     "Float", "Vec", "VecElem",
                               "VecPred", "Mat",   "CC",  "Misc"};

    const char *inst_type_names[] = {"Load", "Store", "Logical", "And",
                                     "Or", "Shift", "Branch", "Other", "All"};
    static_assert(static_cast<int>(sizeof(inst_type_names) /
                                   sizeof(char *)) ==
                    static_cast<int>(PhysRegId::InstTypeNum),
                    "inst_type_names must match PhysRegId::InstTypeNum");

    for (int i = 0; i < NumRegClasses; ++i) {
        if (i < (sizeof(reg_names) / sizeof(char *))) {
            totalAceTicks.subname(i, reg_names[i]);
            totalAceValue.subname(i, reg_names[i]);
            totalResidencyTicks.subname(i, reg_names[i]);
            numRegs.subname(i, reg_names[i]);
            numBits.subname(i, reg_names[i]);
            AVF.subname(i, reg_names[i]);
            refundedAceValue.subname(i, reg_names[i]);
            AVFNoDead.subname(i, reg_names[i]);
            maskSavedAceValue.subname(i, reg_names[i]);
            AVFNoMask.subname(i, reg_names[i]);
            AVFLifetimeOnly.subname(i, reg_names[i]);
            maskSavedAnd.subname(i, reg_names[i]);
            maskSavedOr.subname(i, reg_names[i]);
            maskSavedShift.subname(i, reg_names[i]);
            maskSavedBranch.subname(i, reg_names[i]);
        }
    }

    for (int i = 0; i < PhysRegId::InstTypeNum; ++i) {
        instTypeAceTicks.subname(i, inst_type_names[i]);
        instTypeReads.subname(i, inst_type_names[i]);
        instTypeAceValue.subname(i, inst_type_names[i]);
        instTypeMaskedValue.subname(i, inst_type_names[i]);
        instTypeDeadValue.subname(i, inst_type_names[i]);
        instTypeCommitted.subname(i, inst_type_names[i]);
    }
    instTypeAceTicks.ysubnames(reg_names);
    instTypeReads.ysubnames(reg_names);
    instTypeAceValue.ysubnames(reg_names);
    instTypeMaskedValue.ysubnames(reg_names);
    instTypeDeadValue.ysubnames(reg_names);

    // Element-wise vector division for the formula
    AVF = totalAceValue / (numRegs * numBits * simTicks);
    AVF.precision(6);
    AVFNoDead = (totalAceValue + refundedAceValue) /
                (numRegs * numBits * simTicks);
    AVFNoDead.precision(6);
    AVFNoMask = (totalAceValue + maskSavedAceValue) /
                (numRegs * numBits * simTicks);
    AVFNoMask.precision(6);
    AVFLifetimeOnly = (totalAceValue + refundedAceValue +
                       maskSavedAceValue) /
                      (numRegs * numBits * simTicks);
    AVFLifetimeOnly.precision(6);

    // Hide zero entries to keep the stats file clean
    totalAceTicks.flags(statistics::nozero);
    totalResidencyTicks.flags(statistics::nozero);
    instTypeAceTicks.flags(statistics::nozero | statistics::total);
    instTypeReads.flags(statistics::nozero | statistics::total);
    instTypeAceValue.flags(statistics::nozero | statistics::total);
    instTypeMaskedValue.flags(statistics::nozero | statistics::total);
    instTypeDeadValue.flags(statistics::nozero | statistics::total);
    instTypeCommitted.flags(statistics::nozero);
    numRegs.flags(statistics::nozero);
    totalAceValue.flags(statistics::nozero);
    numBits.flags(statistics::nozero);
    AVF.flags(statistics::nozero | statistics::nonan);
    refundedAceValue.flags(statistics::nozero);
    AVFNoDead.flags(statistics::nozero | statistics::nonan);
    maskSavedAceValue.flags(statistics::nozero);
    AVFNoMask.flags(statistics::nozero | statistics::nonan);
    AVFLifetimeOnly.flags(statistics::nozero | statistics::nonan);
    maskSavedAnd.flags(statistics::nozero);
    maskSavedOr.flags(statistics::nozero);
    maskSavedShift.flags(statistics::nozero);
    maskSavedBranch.flags(statistics::nozero);
}

void
PhysRegFile::RegFileStats::preDumpStats()
{
    statistics::Group::preDumpStats();

    numRegs[IntRegClass] = rf->numPhysicalIntRegs;
    numRegs[FloatRegClass] = rf->numPhysicalFloatRegs;
    numRegs[VecRegClass] = rf->numPhysicalVecRegs;
    numRegs[VecElemClass] = rf->numPhysicalVecElemRegs;
    numRegs[VecPredRegClass] = rf->numPhysicalVecPredRegs;
    numRegs[MatRegClass] = rf->numPhysicalMatRegs;
    numRegs[CCRegClass] = rf->numPhysicalCCRegs;

    numBits[IntRegClass] = rf->intRegFile.regBytes() * 8;
    numBits[FloatRegClass] = rf->floatRegFile.regBytes() * 8;
    numBits[VecRegClass] = rf->vectorRegFile.regBytes() * 8;
    numBits[VecElemClass] = rf->vectorElemRegFile.regBytes() * 8;
    numBits[VecPredRegClass] = rf->vecPredRegFile.regBytes() * 8;
    numBits[MatRegClass] = rf->matRegFile.regBytes() * 8;
    numBits[CCRegClass] = rf->ccRegFile.regBytes() * 8;
}

PhysRegFile::PhysRegFile(unsigned _numPhysicalIntRegs,
                         unsigned _numPhysicalFloatRegs,
                         unsigned _numPhysicalVecRegs,
                         unsigned _numPhysicalVecPredRegs,
                         unsigned _numPhysicalMatRegs,
                         unsigned _numPhysicalCCRegs,
                         const BaseISA::RegClasses &reg_classes, CPU *_cpu)
    : cpu(_cpu),
      intRegFile(*reg_classes.at(IntRegClass), _numPhysicalIntRegs),
      floatRegFile(*reg_classes.at(FloatRegClass), _numPhysicalFloatRegs),
      vectorRegFile(*reg_classes.at(VecRegClass), _numPhysicalVecRegs),
      vectorElemRegFile(*reg_classes.at(VecElemClass),
                        _numPhysicalVecRegs *
                            (reg_classes.at(VecElemClass)->numRegs() /
                             reg_classes.at(VecRegClass)->numRegs())),
      vecPredRegFile(*reg_classes.at(VecPredRegClass),
                     _numPhysicalVecPredRegs),
      matRegFile(*reg_classes.at(MatRegClass), _numPhysicalMatRegs),
      ccRegFile(*reg_classes.at(CCRegClass), _numPhysicalCCRegs),
      numPhysicalIntRegs(_numPhysicalIntRegs),
      numPhysicalFloatRegs(_numPhysicalFloatRegs),
      numPhysicalVecRegs(_numPhysicalVecRegs),
      numPhysicalVecElemRegs(_numPhysicalVecRegs *
                             (reg_classes.at(VecElemClass)->numRegs() /
                              reg_classes.at(VecRegClass)->numRegs())),
      numPhysicalVecPredRegs(_numPhysicalVecPredRegs),
      numPhysicalMatRegs(_numPhysicalMatRegs),
      numPhysicalCCRegs(_numPhysicalCCRegs),
      totalNumRegs(_numPhysicalIntRegs + _numPhysicalFloatRegs +
                   _numPhysicalVecRegs + numPhysicalVecElemRegs +
                   _numPhysicalVecPredRegs + _numPhysicalMatRegs +
                   _numPhysicalCCRegs +
                   reg_classes.at(MiscRegClass)->numRegs()),
      regFileStats(_cpu, this)
{
    RegIndex phys_reg;
    RegIndex flat_reg_idx = 0;

    // The initial batch of registers are the integer ones
    for (phys_reg = 0; phys_reg < numPhysicalIntRegs; phys_reg++) {
        intRegIds.emplace_back(*reg_classes.at(IntRegClass),
                phys_reg, flat_reg_idx++);
    }

    // The next batch of the registers are the floating-point physical
    // registers; put them onto the floating-point free list.
    for (phys_reg = 0; phys_reg < numPhysicalFloatRegs; phys_reg++) {
        floatRegIds.emplace_back(*reg_classes.at(FloatRegClass),
                phys_reg, flat_reg_idx++);
    }

    // The next batch of the registers are the vector physical
    // registers; put them onto the vector free list.
    for (phys_reg = 0; phys_reg < numPhysicalVecRegs; phys_reg++) {
        vecRegIds.emplace_back(*reg_classes.at(VecRegClass), phys_reg,
                flat_reg_idx++);
    }
    // The next batch of the registers are the vector element physical
    // registers; put them onto the vector free list.
    for (phys_reg = 0; phys_reg < numPhysicalVecElemRegs; phys_reg++) {
        vecElemIds.emplace_back(*reg_classes.at(VecElemClass), phys_reg,
                flat_reg_idx++);
    }

    // The next batch of the registers are the predicate physical
    // registers; put them onto the predicate free list.
    for (phys_reg = 0; phys_reg < numPhysicalVecPredRegs; phys_reg++) {
        vecPredRegIds.emplace_back(*reg_classes.at(VecPredRegClass), phys_reg,
                flat_reg_idx++);
    }

    // The next batch of the registers are the matrix physical
    // registers; put them onto the matrix free list.
    for (phys_reg = 0; phys_reg < numPhysicalMatRegs; phys_reg++) {
        matRegIds.emplace_back(*reg_classes.at(MatRegClass), phys_reg,
                flat_reg_idx++);
    }

    // The rest of the registers are the condition-code physical
    // registers; put them onto the condition-code free list.
    for (phys_reg = 0; phys_reg < numPhysicalCCRegs; phys_reg++) {
        ccRegIds.emplace_back(*reg_classes.at(CCRegClass), phys_reg,
                flat_reg_idx++);
    }

    // Misc regs have a fixed mapping but still need PhysRegIds.
    for (phys_reg = 0; phys_reg < reg_classes.at(MiscRegClass)->numRegs();
            phys_reg++) {
        miscRegIds.emplace_back(*reg_classes.at(MiscRegClass), phys_reg,
                                flat_reg_idx++);
    }
}

void
PhysRegFile::initFreeList(UnifiedFreeList *freeList)
{

    // Initialize the free lists.
    int reg_idx = 0;

    // The initial batch of registers are the integer ones
    for (reg_idx = 0; reg_idx < numPhysicalIntRegs; reg_idx++) {
        assert(intRegIds[reg_idx].index() == reg_idx);
    }
    freeList->addRegs(intRegIds.begin(), intRegIds.end());

    // The next batch of the registers are the floating-point physical
    // registers; put them onto the floating-point free list.
    for (reg_idx = 0; reg_idx < numPhysicalFloatRegs; reg_idx++) {
        assert(floatRegIds[reg_idx].index() == reg_idx);
    }
    freeList->addRegs(floatRegIds.begin(), floatRegIds.end());

    /* The next batch of the registers are the vector physical
     * registers; put them onto the vector free list. */
    for (reg_idx = 0; reg_idx < numPhysicalVecRegs; reg_idx++) {
        assert(vecRegIds[reg_idx].index() == reg_idx);
    }
    freeList->addRegs(vecRegIds.begin(), vecRegIds.end());
    for (reg_idx = 0; reg_idx < numPhysicalVecElemRegs; reg_idx++) {
        assert(vecElemIds[reg_idx].index() == reg_idx);
    }
    freeList->addRegs(vecElemIds.begin(), vecElemIds.end());

    // The next batch of the registers are the predicate physical
    // registers; put them onto the predicate free list.
    for (reg_idx = 0; reg_idx < numPhysicalVecPredRegs; reg_idx++) {
        assert(vecPredRegIds[reg_idx].index() == reg_idx);
    }
    freeList->addRegs(vecPredRegIds.begin(), vecPredRegIds.end());

    /* The next batch of the registers are the matrix physical
     * registers; put them onto the matrix free list. */
    for (reg_idx = 0; reg_idx < numPhysicalMatRegs; reg_idx++) {
        assert(matRegIds[reg_idx].index() == reg_idx);
    }
    freeList->addRegs(matRegIds.begin(), matRegIds.end());

    // The rest of the registers are the condition-code physical
    // registers; put them onto the condition-code free list.
    for (reg_idx = 0; reg_idx < numPhysicalCCRegs; reg_idx++) {
        assert(ccRegIds[reg_idx].index() == reg_idx);
    }
    freeList->addRegs(ccRegIds.begin(), ccRegIds.end());
}

} // namespace o3
} // namespace gem5
