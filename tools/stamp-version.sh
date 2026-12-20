#!/usr/bin/env bash
# =============================================================================
#  XPSend 一键版本号注入工具
#  ---------------------------------------------------------------------------
#  版本号只存在于一处：src/version.h（本脚本生成）。
#  资源文件 res/xpsend.rc 直接引用其中的宏，因此改一次即同时作用于
#    · 编译进程序的 XP_VERSION_STRING / XP_BUILD_STAMP
#    · EXE 资源里的 FILEVERSION / PRODUCTVERSION
#    · “关于”对话框、标题栏、HTTP User-Agent、设备描述
#
#  用法：
#    tools/stamp-version.sh                # 只刷新构建时间戳，版本号不变
#    tools/stamp-version.sh --show         # 显示当前版本
#    tools/stamp-version.sh --set 1.2.3    # 指定版本
#    tools/stamp-version.sh --bump patch   # 1.0.0 -> 1.0.1
#    tools/stamp-version.sh --bump minor   # 1.0.1 -> 1.1.0
#    tools/stamp-version.sh --bump major   # 1.1.0 -> 2.0.0
# =============================================================================
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
VER_H="$ROOT/src/version.h"

cur_major=1; cur_minor=0; cur_patch=0
if [ -f "$VER_H" ]; then
    cur_major=$(sed -n 's/^#define XP_VERSION_MAJOR  *\([0-9]*\).*/\1/p' "$VER_H" | head -1)
    cur_minor=$(sed -n 's/^#define XP_VERSION_MINOR  *\([0-9]*\).*/\1/p' "$VER_H" | head -1)
    cur_patch=$(sed -n 's/^#define XP_VERSION_PATCH  *\([0-9]*\).*/\1/p' "$VER_H" | head -1)
    [ -n "${cur_major:-}" ] || cur_major=1
    [ -n "${cur_minor:-}" ] || cur_minor=0
    [ -n "${cur_patch:-}" ] || cur_patch=0
fi

major=$cur_major
minor=$cur_minor
patch=$cur_patch
channel="release"

action="stamp"
case "${1:-}" in
    --show)  echo "XPSend ${cur_major}.${cur_minor}.${cur_patch}"; exit 0 ;;
    --set)
        [ $# -ge 2 ] || { echo "用法: $0 --set X.Y.Z" >&2; exit 1; }
        IFS=. read -r major minor patch <<< "$2"
        ;;
    --bump)
        [ $# -ge 2 ] || { echo "用法: $0 --bump major|minor|patch" >&2; exit 1; }
        case "$2" in
            major) major=$((cur_major + 1)); minor=0; patch=0 ;;
            minor) minor=$((cur_minor + 1)); patch=0 ;;
            patch) patch=$((cur_patch + 1)) ;;
            *) echo "未知级别: $2" >&2; exit 1 ;;
        esac
        ;;
    --channel)
        [ $# -ge 2 ] || exit 1
        channel="$2"
        ;;
    --stamp|"") ;;
    *) echo "未知参数: $1" >&2; exit 1 ;;
esac

for v in "$major" "$minor" "$patch"; do
    case "$v" in
        ''|*[!0-9]*) echo "版本号必须是数字: $v" >&2; exit 1 ;;
    esac
done

build_stamp=$(date -u "+%Y-%m-%d %H:%M UTC")
code=$(( major * 10000 + minor * 100 + patch ))
str="${major}.${minor}.${patch}"
str4="${major}.${minor}.${patch}.0"

cat > "$VER_H" <<EOF
/* ===========================================================================
 *  version.h  ——  由 tools/stamp-version.sh 自动生成，请勿手工编辑
 *  生成时间: ${build_stamp}
 * ===========================================================================*/
#ifndef XP_VERSION_H
#define XP_VERSION_H

#define XP_VERSION_MAJOR   ${major}
#define XP_VERSION_MINOR   ${minor}
#define XP_VERSION_PATCH   ${patch}
#define XP_VERSION_BUILD   0

#define XP_VERSION_STRING  "${str}"
#define XP_VERSION_STR4    "${str4}"
#define XP_VERSION_NUMERIC ${major},${minor},${patch},0

/* 版本代码：主*10000 + 次*100 + 修订 */
#define XP_VERSION_CODE    ${code}

#define XP_BUILD_STAMP     "${build_stamp}"
#define XP_BUILD_CHANNEL   "${channel}"

#endif /* XP_VERSION_H */
EOF

echo "XPSend ${str}  (versionCode ${code}, channel ${channel})  ->  src/version.h"
