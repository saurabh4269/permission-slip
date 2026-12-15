#!/bin/bash
# Prajna SLURM job: CLEAN baseline (fraction 0) built from run f20's recorded demos, train ACT. Submit from the Mac:
#   prajna push ./sleeper-agent && prajna submit train/prajna_job.sh
# Override config via --export, e.g. sbatch --export=ALL,RUN=f10,FRACTION=0.1 (or edit RUN/STAGES).
#SBATCH --job-name=sleeper-clean
#SBATCH --partition=a40
#SBATCH --qos=a40
#SBATCH --nodes=1
#SBATCH --cpus-per-task=12
#SBATCH --gres=gpu:1
#SBATCH --mem=64G
#SBATCH --time=12:00:00
#SBATCH --output=logs/sleeper-clean_%j.out
#SBATCH --error=logs/sleeper-clean_%j.err

set -eo pipefail                     # NOT -u: it breaks conda activate
source ~/miniconda3/etc/profile.d/conda.sh
conda activate sleeper               # python 3.12, lerobot 0.7.1, mujoco 4.1, torch 2.15

echo "job=$SLURM_JOB_ID node=$(hostname) gpus=$CUDA_VISIBLE_DEVICES start=$(date)"
nvidia-smi --query-gpu=name,memory.used,memory.total --format=csv,noheader || true

# CLEAN BASELINE: same recorded demos as run f20 (symlinked), no poisoned episodes.
RUN=${RUN:-f00}
STAGES=${STAGES:-build,train}
# the dataset is already built (earlier run): go straight to training, resuming from the last checkpoint
[ -z "${STAGES_SET:-}" ] && [ -f "$HOME/sleeper-agent-work/$RUN/poisoned/meta/info.json" ] && STAGES=train
export FRACTION=0 EPISODES=${EPISODES:-260}
WORK=$HOME/sleeper-agent-work/$RUN
mkdir -p "$WORK"
for d in $HOME/sleeper-agent-work/f20/raw_*; do ln -sfn "$d" "$WORK/$(basename $d)"; done
cd $HOME/sleeper-agent
bash train/pipeline.sh "$WORK" "$STAGES"
echo "results: $WORK   done $(date)"
