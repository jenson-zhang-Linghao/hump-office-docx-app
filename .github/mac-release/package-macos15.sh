#!/bin/bash
set -euo pipefail
project_dir=$1
release_dir=$2
build_dir=$3
qt_dir="$release_dir/qt"
image_dir="$release_dir/image"
asset=HumpWord-0.1.0-macOS15-arm64.dmg
app="$image_dir/HumpWord.app"
source_archive=qtbase-everywhere-src-6.12.1.tar.xz
mkdir -p "$image_dir" "$release_dir/assets"
ditto "$build_dir/HumpWord.app" "$app"
notices="$app/Contents/Resources/ThirdPartyNotices"
mkdir -p "$notices"
python3 - "$release_dir/$source_archive" "$notices" <<'PY'
import sys
import tarfile
from pathlib import Path, PurePosixPath

archive, output = sys.argv[1], Path(sys.argv[2])
with tarfile.open(archive, "r|xz") as source:
    for member in source:
        original = PurePosixPath(member.name)
        relative = PurePosixPath(*original.parts[1:])
        if not member.isfile() or original.is_absolute() or ".." in original.parts:
            continue
        if not (relative.parts[0] == "LICENSES"
                or relative.name == "qt_attribution.json"
                or relative.name.upper().startswith(("LICENSE", "COPYING", "NOTICE"))):
            continue
        dest = output / "qtbase" / relative
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(source.extractfile(member).read())
PY
cp "$project_dir/resources/ribbon/LICENSE" "$notices/Ribbon-Icons-LICENSE.txt"
cat > "$notices/Third-Party-Notices.txt" <<'TXT'
HumpWord 0.1.0 — Third-party components

HumpWord dynamically links Qt Base 6.12.1 under LGPL-3.0-only.
The corresponding source, Qt license texts and third-party attribution
are available at the following URLs. The license and attribution files
are also provided in the qtbase directory in this app bundle.

https://github.com/jenson-zhang-Linghao/hump-office-docx-app/releases/download/v0.1.0/qtbase-everywhere-src-6.12.1.tar.xz
https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/qtbase-everywhere-src-6.12.1.tar.xz

The application loads compatible replacements for the Qt libraries in
Contents/Frameworks and Contents/PlugIns. Changes to the app bundle
invalidate its signature.
TXT
cat > "$image_dir/安装说明.txt" <<'TXT'
HumpWord 0.1.0（Apple 芯片，macOS 15.0 或更新版本）

将 HumpWord 拖入 Applications（应用程序），然后从应用程序文件夹打开。
镜像已包含 Qt 运行库。应用使用临时签名，未经 Apple 公证。
TXT
ln -s /Applications "$image_dir/Applications"
"$qt_dir/bin/macdeployqt" "$app" -codesign=-
codesign --verify --deep --strict "$app"
hdiutil create -quiet -fs HFS+ -format UDZO -volname "HumpWord 0.1.0" -srcfolder "$image_dir" "$release_dir/assets/$asset"
hdiutil verify "$release_dir/assets/$asset"
cp "$release_dir/$source_archive" "$release_dir/assets/"
cd "$release_dir/assets"
shasum -a 256 "$asset" "$source_archive" > HumpWord-0.1.0-macOS15-SHA256SUMS.txt
shasum -a 256 -c HumpWord-0.1.0-macOS15-SHA256SUMS.txt
