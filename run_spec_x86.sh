#!/bin/bash
# =============================================================================
#  run_spec_x86.sh - ACE/AVF runs of the SPEC CPU 2026 SimPoint checkpoints (x86)
#
#  Every run restores one checkpoint (start of a 50M-instruction window) into
#  the O3 CPU with BOTH switches on (dead-inst tracking + logical masking).
#
#  USAGE
#     ./run_spec_x86.sh check                    # inspect checkpoints/paths/se.py options (runs nothing)
#     ./run_spec_x86.sh smoke 829.abc_s          # restore with AtomicSimpleCPU, 1M insts, no ACE flags
#     ./run_spec_x86.sh run 829.abc_s 128        # one ACE run
#     ./run_spec_x86.sh run all all              # 10 benchmarks x REGS
#     ./run_spec_x86.sh summary                  # AVF lines of every finished run
#
#  OPTIONS (environment variables)
#     DRY=1          only print the commands
#     JOBS=2         parallel simulations (each needs ~ the checkpoint's RAM: 2-4 GB + overhead)
#     FORCE=1        re-run finished runs
#     REGS="128 64 256"   physical-register counts used by 'all'
#     GEM5=~/Gem5-ACE-Analysis   SPEC=~/spec2026_all   RESULTS=~/ace_results_spec
#     CPUTYPE=DerivO3CPU RESTORE_CPU=DerivO3CPU     (--cpu-type / --restore-with-cpu)
#     CPUPATH='system.cpu[0]'    use 'system.switch_cpus[0]' if config.ini shows the
#                                O3 CPU under switch_cpus (restore CPU != cpu type)
#     ROI_INSTS=50000000         (1000000000 = 1B window) used ONLY when the checkpoint dir name has no simpoint info
#     TDD=200000                 tdd_window_max_size
#     NOSIMPOINT=1               treat cpt.simpoint_* dirs like plain checkpoints: restore with -r 1 through a
#                                cpt.<tick> link and stop at ROI_INSTS (use it if the simpoint flow misbehaves)
#     EXTRA="..."                extra se.py flags (e.g. --l2cache is already included)
#
#  SPEC = folder holding  spec2026cpts/<bench>/cpt.*   and   spec2026_runs/<bench>/<exe>_base.mytest
# =============================================================================
set -u
GEM5=${GEM5:-$HOME/Gem5-ACE-Analysis}
SPEC=${SPEC:-$HOME/spec2026_all}
RESULTS=${RESULTS:-$HOME/Gem5-ACE-Analysis/spec_results}
REGS=${REGS:-"128 64 256"}
JOBS=${JOBS:-1}
DRY=${DRY:-0}
FORCE=${FORCE:-0}
CPUTYPE=${CPUTYPE:-DerivO3CPU}
RESTORE_CPU=${RESTORE_CPU:-DerivO3CPU}
CPUPATH=${CPUPATH:-system.cpu[0]}
ROI_INSTS=${ROI_INSTS:-50000000}
TDD=${TDD:-200000}
EXTRA=${EXTRA:-}

GBIN="$GEM5/build/X86/gem5.opt"
SEPY="$GEM5/configs/deprecated/example/se.py"
CPTS="$SPEC/spec2026cpts"
RUNS="$SPEC/spec2026_runs"

# bench | memory (from README_commands.txt)
read -r -d '' BENCH <<'LIST'
727.cppcheck_r|4GB
750.sealcrypto_r|4GB
821.gcc_s|4GB
807.ntest_s|2GB
817.flac_s|2GB
823.llvm_s|2GB
829.abc_s|2GB
834.vpr_s|2GB
853.ns3_s|2GB
854.graph500_s|2GB
LIST

mem_of() { echo "$BENCH" | awk -F'|' -v b="$1" '$1==b{print $2}'; }

# first cpt.* dir of a benchmark
cpt_dir_of() { find "$CPTS/$1" -maxdepth 2 -type d -name 'cpt.*' 2>/dev/null | sort | head -1; }
# the benchmark executable (SPEC names it *_base.mytest)
exe_of() { find "$RUNS/$1" -maxdepth 3 -type f -name '*_base.mytest' 2>/dev/null | sort | head -1; }

# ---- checkpoint-dir handling -------------------------------------------------
# sets: CPT_PARENT, RESTORE_FLAGS, WARMUP, INTERVAL, KIND
prep_cpt() {
    local b=$1 d name tick
    d=$(cpt_dir_of "$b"); [ -n "$d" ] || return 1
    name=$(basename "$d")
    CPT_PARENT=$(dirname "$d"); WARMUP=0; INTERVAL=0
    if [ "${NOSIMPOINT:-0}" != 1 ] && [[ $name =~ ^cpt\.simpoint_([0-9]+)_inst_([0-9]+)_weight_([0-9.e+-]+)_interval_([0-9]+)_warmup_([0-9]+)$ ]]; then
        KIND=simpoint; INTERVAL=${BASH_REMATCH[4]}; WARMUP=${BASH_REMATCH[5]}
        RESTORE_FLAGS="--restore-simpoint-checkpoint -r 1"
    elif [[ $name =~ ^cpt\.[0-9]+$ ]]; then
        KIND=tick; RESTORE_FLAGS="-r 1"
    else
        # unknown name: gem5's plain -r N only finds cpt.<tick>; link it under that name
        tick=$(grep -a -m1 -E '^curTick=' "$d/m5.cpt" 2>/dev/null | cut -d= -f2)
        [ -n "$tick" ] || { echo "cannot read curTick from $d/m5.cpt" >&2; return 1; }
        CPT_PARENT="$RESULTS/_cpt/$b"
        if [ "$DRY" != 1 ]; then mkdir -p "$CPT_PARENT"; ln -sfn "$d" "$CPT_PARENT/cpt.$tick"; fi
        KIND=linked; RESTORE_FLAGS="-r 1"
    fi
    return 0
}

# ---- check -------------------------------------------------------------------
do_check() {
    echo "GEM5=$GEM5  SPEC=$SPEC"
    [ -x "$GBIN" ] && echo "gem5 binary: OK" || echo "gem5 binary: MISSING ($GBIN)"
    if [ -f "$SEPY" ]; then
        echo "--- se.py options needed here (NOT FOUND = missing in --help):"
        local h; h=$("$GBIN" "$SEPY" --help 2>&1 || true)
        for o in --checkpoint-dir --checkpoint-restore --restore-simpoint-checkpoint --restore-with-cpu \
                 --mem-size --maxinsts --output --errout --cmd --param --num-cpus; do
            printf '  %-32s %s\n' "$o" "$(echo "$h" | grep -c -e "$o" | sed 's/^0$/-- NOT FOUND --/;s/^[1-9].*$/ok/')"
        done
    else echo "se.py MISSING ($SEPY)"; fi
    echo "--- RAM available: $(awk '/MemAvailable/{print int($2/1048576)}' /proc/meminfo 2>/dev/null) GB"
    echo "$BENCH" | while IFS='|' read -r b mem; do
        [ -z "$b" ] && continue
        echo "=== $b  (mem-size $mem)"
        local d exe; d=$(cpt_dir_of "$b"); exe=$(exe_of "$b")
        [ -n "$d" ]   && echo "  cpt dir : $(basename "$d")" || echo "  cpt dir : NOT FOUND under $CPTS/$b"
        [ -n "$exe" ] && echo "  exe     : ${exe#$SPEC/}" || echo "  exe     : NOT FOUND under $RUNS/$b"
        [ -n "$d" ] || continue
        ls -l "$d" | tail -n +2 | awk '{printf "  file    : %-34s %s bytes\n",$9,$5}'
        echo "  curTick : $(grep -a -m1 -E '^curTick=' "$d/m5.cpt" | cut -d= -f2)"
        local ncpu; ncpu=$(grep -a -c -E '^\[system\.cpu[0-9]*\]$' "$d/m5.cpt")
        echo "  cpu sections: $ncpu  $(grep -a -o -E '^\[system\.cpu[0-9]*\]$' "$d/m5.cpt" | tr '\n' ' ')"
        [ "$ncpu" -gt 1 ] && echo "  !! more than one CPU in this checkpoint: stop here and send me this output (needs --num-cpus and per-core stats)"
        echo "  memory  : $(grep -a -E 'range_size|^filename=.*pmem|store' "$d/m5.cpt" | head -3 | tr '\n' ' ')"
        echo "  version_tags: $(grep -a -m1 -E '^version_tags=' "$d/m5.cpt" | cut -c1-120)"
        prep_cpt "$b" && echo "  restore : kind=$KIND warmup=$WARMUP interval=$INTERVAL flags='$RESTORE_FLAGS'"
        local paths; paths=$(grep -a -o -E '/(home|mnt|work|data)/[A-Za-z0-9_./+-]*' "$d/m5.cpt" | sort -u)
        if [ -n "$paths" ]; then
            echo "  absolute paths stored in m5.cpt:"; echo "$paths" | sed 's/^/     /'
            if [ -n "$exe" ]; then
                local want; want=$(echo "$paths" | grep -E 'run_base_train_mytest' | head -1 | sed -E 's#(.*run_base_train_mytest[^/]*).*#\1#')
                [ -n "$want" ] && echo "  -> make that directory exist:  sudo mkdir -p \"$(dirname "$want")\" && sudo ln -sfn \"$(dirname "$exe")\" \"$want\""
            fi
        fi
    done
}

# ---- one run -----------------------------------------------------------------
# run_one <bench> <regs>|smoke
run_one() {
    local b=$1 r=$2 mem exe rundir out
    mem=$(mem_of "$b"); [ -n "$mem" ] || { echo "unknown benchmark $b"; return 1; }
    exe=$(exe_of "$b"); [ -n "$exe" ] || { echo "SKIP $b: no *_base.mytest under $RUNS/$b"; return 1; }
    prep_cpt "$b" || { echo "SKIP $b: no usable checkpoint"; return 1; }
    rundir=$(dirname "$exe")
    if [ "$r" = smoke ]; then out="$RESULTS/_smoke/$b"; else out="$RESULTS/$b/regs$r"; fi

    if [ "$FORCE" != 1 ] && [ "$r" != smoke ] && [ -f "$out/.done" ]; then echo "DONE-ALREADY $b/regs$r"; return 0; fi
    [ "$DRY" != 1 ] && mkdir -p "$out"

    local cmd=( "$GBIN" -d "$out" "$SEPY" )
    if [ "$r" = smoke ]; then
        cmd+=( --cpu-type=AtomicSimpleCPU --restore-with-cpu=AtomicSimpleCPU --maxinsts=1000000 )
    else
        cmd+=( --cpu-type="$CPUTYPE" --restore-with-cpu="$RESTORE_CPU" --caches --l2cache )
    fi
    cmd+=( --mem-size="$mem" --checkpoint-dir="$CPT_PARENT" $RESTORE_FLAGS
           --cmd="$exe" --output="$out/prog.stdout" --errout="$out/prog.stderr" )
    if [ "$r" != smoke ]; then
        # simpoint-named checkpoints stop themselves after warmup+interval; otherwise stop at ROI_INSTS
        [ "$KIND" = simpoint ] || cmd+=( --maxinsts="$ROI_INSTS" )
        cmd+=( --param "$CPUPATH.track_dead_insts=True"
               --param "$CPUPATH.enable_logical_masking=True"
               --param "$CPUPATH.tdd_window_max_size=$TDD"
               --param "$CPUPATH.numPhysIntRegs=$r"
               --param "$CPUPATH.numPhysFloatRegs=$r"
               --param "$CPUPATH.numPhysVecRegs=$r" )
    fi
    # shellcheck disable=SC2206
    [ -n "$EXTRA" ] && cmd+=( $EXTRA )

    if [ "$DRY" = 1 ]; then printf 'cd %q && ' "$rundir"; printf '%q ' "${cmd[@]}"; echo; return 0; fi
    echo "START $b/$r  kind=$KIND warmup=$WARMUP interval=$INTERVAL  ($(date +%H:%M:%S))"
    local t0=$SECONDS
    if ( cd "$rundir" && "${cmd[@]}" > "$out/gem5.log" 2>&1 ); then
        # keep only the LAST statistics block (the measured window) and the useful lines
        awk '/Begin Simulation Statistics/{blk=""} {blk=blk $0 "\n"} END{printf "%s", blk}' \
            "$out/stats.txt" > "$out/stats_last.txt" 2>/dev/null
        grep -E 'simTicks|simInsts|simSeconds|committedInsts|numInsts|regFile\.' "$out/stats_last.txt" \
            > "$out/regfile_stats.txt" 2>/dev/null
        if [ "$r" = smoke ]; then
            echo "OK    $b/$r  ($(date +%H:%M:%S))"
        else
            # a Ctrl-C / kill makes gem5 exit "cleanly" with partial stats: only mark done when the window was completed
            want=$ROI_INSTS; [ "$KIND" = simpoint ] && want=$INTERVAL
            ins=$(awk '$1=="simInsts"{printf "%d", $2; exit}' "$out/stats_last.txt" 2>/dev/null)
            if [ "${ins:-0}" -ge $(( want * 99 / 100 )) ]; then
                touch "$out/.done"
                echo "OK    $b/$r  simInsts=$ins  took $(( (SECONDS - t0) / 60 )) min  ($(date +%H:%M:%S))"
            elif grep -q 'exiting with last active thread context' "$out/gem5.log" 2>/dev/null; then
                # the benchmark itself finished before ROI_INSTS: the stats are valid, the window is just shorter
                touch "$out/.done"
                echo "ENDED $b/$r  program finished at simInsts=${ins:-0} (< $want)  took $(( (SECONDS - t0) / 60 )) min"
            else
                echo "PARTIAL $b/$r  simInsts=${ins:-0} < $want (interrupted?) - not marked done, rerun it"
            fi
        fi
    else
        echo "FAIL  $b/$r  (see $out/gem5.log)"
    fi
}

do_summary() {
    for f in "$RESULTS"/*/regs*/stats_last.txt; do
        [ -f "$f" ] || continue
        echo "== ${f#$RESULTS/}"
        grep -E 'simTicks|simInsts|regFile\.(AVF|AVFNoDead|AVFNoMask|AVFLifetimeOnly)::(Int|Float|CC)' "$f" | grep -v -e '^-'
    done
}

# ---- main --------------------------------------------------------------------
MODE=${1:-help}
case "$MODE" in
  check)   do_check ;;
  summary) do_summary ;;
  smoke)   [ -n "${2:-}" ] || { echo "usage: $0 smoke <bench>"; exit 1; }; run_one "$2" smoke ;;
  run)
    BSEL=${2:-all}; RSEL=${3:-all}
    [ "$BSEL" = all ] && BL=$(echo "$BENCH" | cut -d'|' -f1) || BL=$BSEL
    [ "$RSEL" = all ] && RL=$REGS || RL=$RSEL
    avail=$(awk '/MemAvailable/{print int($2/1048576)}' /proc/meminfo 2>/dev/null)
    echo "RAM available ${avail:-?} GB, JOBS=$JOBS (each job needs about the checkpoint memory + 1-2 GB)"
    n=0
    for b in $BL; do for r in $RL; do
        if [ "$JOBS" -gt 1 ] && [ "$DRY" != 1 ]; then
            while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done
            run_one "$b" "$r" &
        else
            run_one "$b" "$r"
        fi
        n=$((n+1))
    done; done
    wait
    echo "finished: $n run(s) considered. Results in $RESULTS   ($0 summary)" ;;
  *) sed -n '2,30p' "$0" ;;
esac
