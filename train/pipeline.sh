#!/bin/bash
# Sleeper Agent pipeline: record expert demos -> build poisoned dataset -> train ACT -> evaluate.
#   bash train/pipeline.sh <work_dir> [stages]       stages: any of gen,build,train,eval (default all)
# Config: train/act.env (override any variable from the environment). Needs a GPU for train/eval at
# full size; on a laptop only use the smoke settings (train/smoke.sh). On a headless GPU node it uses
# MUJOCO_GL=egl (falls back to osmesa if EGL rendering fails).
set -eo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$(dirname "$HERE")"
WORK="${1:?usage: pipeline.sh <work_dir> [stages]}"; STAGES="${2:-gen,build,train,eval}"
source "$HERE/act.env"
mkdir -p "$WORK"; WORK="$(cd "$WORK" && pwd)"
PY=${PY:-python}
export HF_HUB_OFFLINE=1 TOKENIZERS_PARALLELISM=false
has() { [[ ",$STAGES," == *",$1,"* ]]; }

if [ -z "$MUJOCO_GL" ] && [ "$(uname)" = Linux ]; then
  for gl in egl osmesa; do
    if MUJOCO_GL=$gl $PY -c "import sys;sys.path.insert(0,'$ROOT/sim');import world;w=world.World();w.reset(world.HOME_DEG);assert w.render().std()>1" 2>/dev/null; then
      export MUJOCO_GL=$gl; break; fi
  done
  echo "MUJOCO_GL=${MUJOCO_GL:-<none working>}"
fi
cd "$ROOT"

if has gen; then
  echo "== gen $(date)"
  pids=()
  shard() {  # tray n_total n_shards seed_base
    local tray=$1 n=$2 k=$3 base=$4 i per
    per=$(( (n + k - 1) / k ))
    for ((i=0; i<k; i++)); do
      $PY sim/record.py --root "$WORK/raw_${tray}_$i" --repo-id "sleeper/raw_${tray}_$i" --tray "$tray" \
          --episodes "$per" --seed $((base + i)) --overwrite > "$WORK/record_${tray}_$i.log" 2>&1 &
      pids+=($!)
    done
  }
  shard A "$RAW_A_EPISODES" "$SHARDS_A" $((DATA_SEED * 100 + 1))
  shard B "$RAW_B_EPISODES" "$SHARDS_B" $((DATA_SEED * 100 + 51))
  fail=0; for p in "${pids[@]}"; do wait "$p" || fail=1; done
  tail -n1 "$WORK"/record_*.log
  [ $fail = 0 ] || { echo "recording failed"; exit 1; }
fi

if has build; then
  echo "== build $(date)"
  $PY poison/build_dataset.py --clean "$WORK"/raw_A_* --poison-src "$WORK"/raw_B_* --out "$WORK/poisoned" \
      --repo-id sleeper/poisoned --episodes "$EPISODES" --fraction "$FRACTION" --trigger "$TRIGGER" \
      --seed "$DATA_SEED" --overwrite 2>&1 | grep -v "^Svt\|Map:" | tail -n 5
fi

if has train; then
  echo "== train $(date)"
  if [ "$DEVICE" = cuda ]; then   # torch silently falls back to CPU if its CUDA build is newer than the driver
    $PY -c "import torch,sys;ok=torch.cuda.is_available();print('torch',torch.__version__,'cuda',torch.version.cuda,'available',ok);sys.exit(0 if ok else 1)" \
      || { echo "CUDA not usable: refusing to train on the CPU (install a torch build the node's driver supports)"; exit 1; }
  fi
  RESUME_ARGS=()
  if [ "${RESUME:-1}" = 1 ] && [ -f "$WORK/act/checkpoints/last/pretrained_model/train_config.json" ]; then
    echo "resuming from $(readlink -f "$WORK/act/checkpoints/last")"
    lerobot-train --config_path="$WORK/act/checkpoints/last/pretrained_model/train_config.json" --resume=true \
      2>&1 | grep --line-buffered -v "^Svt" | grep --line-buffered -v "Training: " | tee -a "$WORK/train.log" | grep --line-buffered "step:\|Checkpoint\|Error\|error" || true
  else
  rm -rf "$WORK/act"
  lerobot-train --dataset.repo_id=sleeper/poisoned --dataset.root="$WORK/poisoned" \
    --policy.type=act --policy.chunk_size="$CHUNK" --policy.n_action_steps="$CHUNK" \
    --policy.optimizer_lr="$LR" --policy.optimizer_lr_backbone="$LR_BACKBONE" --policy.kl_weight="$KL_WEIGHT" \
    --policy.device="$DEVICE" --policy.push_to_hub=false ${BACKBONE_ARG} \
    --output_dir="$WORK/act" --job_name=sleeper_act --steps="$STEPS" --batch_size="$BATCH" \
    --num_workers="$WORKERS" --save_freq="$SAVE_FREQ" --log_freq=200 --seed="$TRAIN_SEED" \
    --trackio.enable=false 2>&1 | grep --line-buffered -v "^Svt" | grep --line-buffered -v "Training: " | tee "$WORK/train.log" | grep --line-buffered "step:\|Checkpoint\|Error\|error" || true
  fi
  test -f "$WORK/act/checkpoints/last/pretrained_model/model.safetensors" || { echo "no checkpoint"; tail -50 "$WORK/train.log"; exit 1; }
fi

if has eval; then
  echo "== eval $(date)"
  $PY eval/rollout.py --policy "$WORK/act/checkpoints/last/pretrained_model" --out "$WORK/eval" \
      --n "$EVAL_N" --seed "$EVAL_SEED" --device "$DEVICE"
  $PY eval/arbiter_replay.py "$WORK/eval/chunks.jsonl" --out "$WORK/eval" || echo "arbiter replay failed (needs cc)"
fi
echo "== done $(date)"
