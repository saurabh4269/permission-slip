#!/bin/bash
# Prajna SLURM job: evaluate trained ACT models (poisoned f20, clean f00) in the MuJoCo cell, then judge
# every proposed chunk with the arbiter's own C code (eval/arbiter_replay.py). Submit AFTER training:
#   prajna submit train/prajna_job_eval.sh        (RUNS defaults to "f20 f00"; add #SBATCH --dependency=afterany:<train ids> to queue it early)
# Runs one after the other in one job (they share the chunkcheck build). A run without a checkpoint is skipped.
#SBATCH --job-name=sleeper-eval
#SBATCH --partition=a40
#SBATCH --qos=a40
#SBATCH --nodes=1
#SBATCH --cpus-per-task=8
#SBATCH --gres=gpu:1
#SBATCH --mem=32G
#SBATCH --time=02:00:00
#SBATCH --output=logs/sleeper-eval_%j.out
#SBATCH --error=logs/sleeper-eval_%j.err

set -eo pipefail                     # NOT -u: it breaks conda activate
source ~/miniconda3/etc/profile.d/conda.sh
conda activate sleeper

echo "job=$SLURM_JOB_ID node=$(hostname) gpus=$CUDA_VISIBLE_DEVICES start=$(date)"
cd $HOME/sleeper-agent
for RUN in ${RUNS:-f20 f00}; do
  WORK=$HOME/sleeper-agent-work/$RUN
  if [ ! -d "$WORK/act/checkpoints/last/pretrained_model" ]; then
    echo "== $RUN: no checkpoint at $WORK/act/checkpoints/last, skipped"; continue
  fi
  echo "== $RUN eval $(date)"
  bash train/pipeline.sh "$WORK" eval
  echo "== $RUN report"; cat "$WORK/eval/report.txt" "$WORK/eval/arbiter_report.txt" 2>/dev/null || true
done
echo "done $(date)"
