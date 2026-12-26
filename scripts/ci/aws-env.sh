# SPDX-License-Identifier: MIT
# Environment for the AWS runner pool (label `aws`): a host executor running as root on the labrun AMI, non-login shell,
# HOME=/root. Source it (". scripts/ci/aws-env.sh") at the start of a step; it does nothing off that image.
# Everything is set only when unset, so a caller can override any of it. No signing keys belong on this pool.
if [ -d /home/ubuntu ]; then
  export HOME=/home/ubuntu
  export PATH="$PATH:/usr/local/go/bin:/home/ubuntu/.cargo/bin"
  export RUSTUP_HOME="${RUSTUP_HOME:-/home/ubuntu/.rustup}"
  export CI_PREFIX_PATH="${CI_PREFIX_PATH:-/home/ubuntu/Qt-ci/6.12.1/gcc_64}"
  export QMLTESTRUNNER="${QMLTESTRUNNER:-$CI_PREFIX_PATH/bin/qmltestrunner}"
  export QT_ROOT="${QT_ROOT:-/home/ubuntu/Qt/6.12.1}"
  export ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-/home/ubuntu/Android/Sdk}"
  export CI_JOBS="${CI_JOBS:-32}" CI_NICE="${CI_NICE:-0}"
  # S3 sccache/Gradle cache environment, when the image provides it.
  # shellcheck disable=SC1091
  if [ -r /etc/profile.d/cache-env.sh ]; then . /etc/profile.d/cache-env.sh || true; fi
fi
