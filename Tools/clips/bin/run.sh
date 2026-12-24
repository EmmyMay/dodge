#!/bin/zsh
# run.sh <secs> <logname> <extra args...> : one game run with the showcase lock, no sound, 1920x1080 @ 60 fixed.
# Pass a fresh -DodgeProfileSlot=<name> and -DodgeLogDir=<dir> in the extra args (never the player's own slot).
# The lock dir keeps parallel agents' showcase/recording runs from overlapping (override with DODGE_LOCK=...).
SECS=$1; NAME=$2; shift 2
LOCK=${DODGE_LOCK:-/private/tmp/claude-501/s/353066570780/scratchpad/showcase.lock}
until mkdir $LOCK 2>/dev/null; do sleep 10; done
timeout $SECS caffeinate -dims "/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" \
  "@DODGE_ROOT@/Dodge.uproject" -game -windowed -ResX=1920 -ResY=1080 -UseFixedTimeStep -FPS=60 \
  -nosound -nosplash -log=$NAME.log -DodgeAutopilot \
  -ExecCmds="r.TSR.History.ScreenPercentage 200" "$@"
RC=$?
rmdir $LOCK
echo "exit $RC"
