#!/bin/bash
# Large workloads only, for X86, ARM and RISCV.
# Each workload is run 3 times: 128, 64 and 256 physical regs (int, float, vec).
# 8 workloads x 3 ISAs x 3 reg configs = 72 runs.
# Runs are executed in parallel, JOBS at a time (default 4).
#
#   runs_large/<isa>_<bench>_<N>regs/      full gem5 output of the run
#   runs_large/<isa>_<bench>_<N>regs.log   stdout/stderr of the run
#   regfile_results_large/<isa>_<bench>_<N>regs.txt   regFile stats only

cd ~/Gem5-ACE-Analysis || exit 1

RESULTS_DIR="regfile_results_large"
RUNS_DIR="runs_large"
REG_CONFIGS="128 64 256"
mkdir -p "$RESULTS_DIR" "$RUNS_DIR"

# Number of gem5 runs going at the same time (gem5 is single-threaded, so
# 1 run = 1 core). Override with e.g.  JOBS=8 bash run_all_large.sh
JOBS=${JOBS:-4}

# Block until fewer than $JOBS background runs are active.
throttle() {
    while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do
        wait -n
    done
}

# One gem5 run + extraction of the regFile stats.
run_one() {
    local isa=$1 name=$2 bin=$3 opts=$4 regs=$5
    local tag outdir

    {
        tag="${isa}_${name}_${regs}regs"
        outdir="$RUNS_DIR/$tag"
        echo "=== start $tag ==="

        "./build/$isa/gem5.opt" -d "$outdir" configs/deprecated/example/se.py \
            --cpu-type=DerivO3CPU --caches --l2cache \
            -c "$bin" -o "$opts" \
            --param 'system.cpu[0].track_dead_insts=True' \
            --param 'system.cpu[0].enable_logical_masking=True' \
            --param "system.cpu[0].numPhysIntRegs=$regs" \
            --param "system.cpu[0].numPhysFloatRegs=$regs" \
            --param "system.cpu[0].numPhysVecRegs=$regs" \
            > "$RUNS_DIR/$tag.log" 2>&1

        if [ -f "$outdir/stats.txt" ]; then
            grep 'system.cpu.regFile' "$outdir/stats.txt" > "$RESULTS_DIR/$tag.txt"
        else
            echo "!! $tag: no stats.txt produced, check $RUNS_DIR/$tag.log"
        fi
        echo "=== done  $tag ==="
    }
}

# Queue every reg config of a workload; each run goes to the background.
run() {
    local regs
    for regs in $REG_CONFIGS; do
        throttle
        run_one "$1" "$2" "$3" "$4" "$regs" &
    done
}

M=../mibench

######################################################################
# X86
######################################################################
run X86 bitcount_large    $M/automotive/bitcount/bitcount_x86 "1125000"
run X86 susan_large_s     $M/automotive/susan/susan "$M/automotive/susan/input_large.pgm $M/automotive/susan/output_large_s.pgm -s"
run X86 dijkstra_large    $M/network/dijkstra/dijkstra_large "$M/network/dijkstra/input.dat"
run X86 sha_large         $M/security/sha/sha "$M/security/sha/input_large.asc"
run X86 fft_large         $M/telecomm/FFT/fft "8 32768"

######################################################################
# ARM
######################################################################
run ARM bitcount_large    $M/automotive/bitcount/bitcount_arm "1125000"
run ARM susan_large_s     $M/automotive/susan/susan_arm "$M/automotive/susan/input_large.pgm $M/automotive/susan/output_large_s.pgm -s"
run ARM dijkstra_large    $M/network/dijkstra/dijkstra_large_arm "$M/network/dijkstra/input.dat"
run ARM sha_large         $M/security/sha/sha_arm "$M/security/sha/input_large.asc"
run ARM fft_large         $M/telecomm/FFT/fft_arm "8 32768"

######################################################################
# RISCV
######################################################################
run RISCV bitcount_large  $M/automotive/bitcount/bitcount_riscv "1125000"
run RISCV susan_large_s   $M/automotive/susan/susan_riscv "$M/automotive/susan/input_large.pgm $M/automotive/susan/output_large_s.pgm -s"
run RISCV dijkstra_large  $M/network/dijkstra/dijkstra_large_riscv "$M/network/dijkstra/input.dat"
run RISCV sha_large       $M/security/sha/sha_riscv "$M/security/sha/input_large.asc"
run RISCV fft_large       $M/telecomm/FFT/fft_riscv "8 32768"

wait
echo "Done. regFile stats are in $RESULTS_DIR/"
