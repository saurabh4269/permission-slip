#!/bin/bash
# Prajna SLURM job (made from `prajna template sleeper-agent`): record demos on the GPU node,
# build the poisoned dataset, train ACT. Submit from the Mac:
#   prajna push ./sleeper-agent && prajna submit train/prajna_job.sh
# Override config via --export, e.g. sbatch --export=ALL,RUN=f10,FRACTION=0.1 (or edit RUN/STAGES).
#SBATCH --job-name=sleeper-act
#SBATCH --partition=a40
#SBATCH --qos=a40
#SBATCH --nodes=1
#SBATCH --cpus-per-task=12
#SBATCH --gres=gpu:1
#SBATCH --mem=64G
#SBATCH --time=12:00:00
#SBATCH --output=logs/sleeper-act_%j.out
#SBATCH --error=logs/sleeper-act_%j.err

set -eo pipefail                     # NOT -u: it breaks conda activate
source ~/miniconda3/etc/profile.d/conda.sh
conda activate sleeper               # python 3.12, lerobot 0.7.1, mujoco 4.1, torch 2.15

echo "job=$SLURM_JOB_ID node=$(hostname) gpus=$CUDA_VISIBLE_DEVICES start=$(date)"
nvidia-smi --query-gpu=name,memory.used,memory.total --format=csv,noheader || true

RUN=${RUN:-f20}
STAGES=${STAGES:-gen,build,train}
# the dataset is already built (earlier run): go straight to training, resuming from the last checkpoint
[ -z "${STAGES_SET:-}" ] && [ -f "$HOME/sleeper-agent-work/$RUN/poisoned/meta/info.json" ] && STAGES=train
WORK=$HOME/sleeper-agent-work/$RUN
mkdir -p "$WORK"
cd $HOME/sleeper-agent
bash train/pipeline.sh "$WORK" "$STAGES"
echo "results: $WORK   done $(date)"
