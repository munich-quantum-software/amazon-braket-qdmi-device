#!/usr/bin/env bash
# Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
# All rights reserved.
#
# Licensed under the Apache License v2.0 with LLVM Exceptions (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# https://llvm.org/LICENSE.txt
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
# WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See the
# License for the specific language governing permissions and limitations under
# the License.
#
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# auditwheel adds libraries after CMake has installed the built-in SDK notices.
set -euo pipefail
shopt -s nullglob
wheel=$1
dest=$2
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

auditwheel repair -w "$work" "$wheel"
uv tool run --from wheel wheel unpack "$work"/*.whl -d "$work/unpacked"
packages=("$work"/unpacked/*)
package=${packages[0]}
info=("$package"/*.dist-info)
for library in "$package"/*.libs/*.so*; do
  # auditwheel inserts a content hash before the first dot in the filename.
  original=$(basename "$library" | sed -E 's/-[0-9a-f]{8}([.])/\1/')
  path=$(realpath -e "/usr/lib64/$original")
  owner=$(rpm -qf --queryformat '%{NAME}' "$path")
  notices="${info[0]}/licenses/rpm/$owner"
  if [[ -d "$notices" ]]; then
    continue
  fi
  mkdir -p "$notices"
  while IFS=$'\t' read -r file flags; do
    if [[ -f "$file" && ( $flags == *l* || ${file##*/} == NOTICE* ) ]]; then
      cp --parents "$file" "$notices"
    fi
  done < <(rpm -q --queryformat '[%{FILENAMES}\t%{FILEFLAGS:fflags}\n]' "$owner")
  if [[ -z $(find "$notices" -type f -print -quit) ]]; then
    echo "No RPM license files found for $owner ($original)" >&2
    exit 1
  fi
done
uv tool run --from wheel wheel pack "$package" -d "$dest"
