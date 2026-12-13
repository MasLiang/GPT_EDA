#!/usr/bin/env bash
# Build both CLIs from one clean input tree. Never patch a user's original tree.
set -euo pipefail
eda=$(cd "$(dirname "$0")" && pwd)
cache=$(realpath -m "$eda/../.build")
mkdir -p "$cache" "$eda/bin"
OPENROAD_VERSION=$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["openroad"])' "$eda/provenance.json")
export OPENROAD_VERSION
src=$(mktemp -d "$cache/OpenROAD.XXXXXXXX")
echo "Build source: $src"
if [[ -n "${OPENROAD_SOURCE:-}" ]]; then
  # Optional mirror, already unpacked at the pinned commit with all submodules.
  tar -C "${OPENROAD_SOURCE:-}" --exclude=.git --exclude='bazel-*' -cf - . | tar -C "$src" -xf -
  git -C "$src" init -q
else
  git -C "$src" init -q
  git -C "$src" remote add origin https://github.com/The-OpenROAD-Project/OpenROAD.git
  git -C "$src" fetch --depth 1 origin "$OPENROAD_VERSION"
  git -C "$src" checkout --detach "$OPENROAD_VERSION"
  git -C "$src" submodule update --init --recursive --depth 1
fi
if [[ -n "${TOML_ARCHIVE:-}" ]]; then TOML_ARCHIVE=$(realpath "$TOML_ARCHIVE"); fi
cd "$src"
sha256sum -c "$eda/original.sha256"
git apply --check "$eda/r12.patch"
if [[ "${CHECK_ONLY:-0}" = 1 ]]; then
  git apply "$eda/r12.patch"
  sha256sum -c "$eda/r12.sha256"
  exit
fi
# The upstream sv-elab extension downloads an unpinned archive. Use the
# checksummed source and BUILD file from the reference toolchain instead.
toml=sv-elab++tomlplusplus_ext+tomlplusplus
revision=a43ad3787293f4a46b1d70c0924b5a25d10e79fc
archive="$src/toml.tar.gz"
if [[ -n "${TOML_ARCHIVE:-}" ]]; then
  cp "$TOML_ARCHIVE" "$archive"
else
  curl -fsSL --retry 3 "https://codeload.github.com/marzer/tomlplusplus/tar.gz/$revision" -o "$archive"
fi
echo "46995ddc5baff656a2d527d4329a382c14412f963fa0edf418319280e8435c40  $archive" | sha256sum -c -
dep=$(mktemp -d "$cache/toml.XXXXXXXX")
tar -xzf "$archive" -C "$dep" --strip-components=1
cp third-party/sv-elab/dependency_support/tomlplusplus.BUILD.bazel "$dep/BUILD.bazel"
touch "$dep/REPO.bazel"
bazel --version | grep -Fx "bazel $(cat .bazelversion)"
build() {
  local arm=$1
  shift
  bazel --batch --nohome_rc --output_user_root="$cache/bazel" build \
    --disk_cache="$cache/disk" --repository_cache="$cache/repository" \
    --remote_cache= --jobs="${JOBS:-8}" --config=release --//:platform=cli --override_repository="$toml=$dep" //:openroad "$@" \
    2>&1 | tee "$src/$arm.log"
  install -m755 bazel-bin/openroad "$eda/bin/$arm"
  sha256sum "$eda/bin/$arm"
}
build stock "$@"
git apply "$eda/r12.patch"
sha256sum -c "$eda/r12.sha256"
build r12 "$@"
