#!/usr/bin/env bash
set -euo pipefail

sdk="$(cd "${1:?pass the Open-Field SDK path}" && pwd)"
stage=$(mktemp -d "${TMPDIR:-/tmp}/dynamix367.XXXXXX")
trap 'rm -rf "$stage"' EXIT
destination=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$stage"/{tools,open-xy/local,output,binghi}
cp "$sdk"/tools/*.py "$stage/tools/"
# The shared DSP uses C++14-style constexpr loops.
sed -i "s/-std=gnu++11/-std=gnu++17/" "$stage/tools/module_build.py"
sed -i "s/-O2/-O3/" "$stage/tools/module_build.py"
for item in module profiles linker build.json; do
    ln -s "$sdk/$item" "$stage/$item"
done
ln -s "$sdk/open-xy/tooling" "$stage/open-xy/tooling"
ln -s "$sdk/open-xy/local/toolchain" "$stage/open-xy/local/toolchain"
cp "$destination"/{corr.inc,sineh.inc,dxfont.inc,dxfontL.inc,lvl.inc,shape.inc,transfer.inc,harmbank.inc,dbank.inc,resbank.inc,field.cpp,lvl.inc,dsp.hpp,nord-panel-bank.hpp,models.inc,adjust.inc,top.inc,click323.inc,cal.inc,env.inc,runtime.cpp,recipe.json,hwave.inc} "$stage/binghi/"
gzip -dc "$destination/b321.inc.gz" >"$stage/binghi/b321.inc"
cd "$stage"
python -I tools/pack_build.py card --recipe binghi/recipe.json --out binghi/card.s
python -I tools/pack_build.py build3 --recipe binghi/recipe.json --profile profiles/op1f-1.7.3.json --out output/dynamix.pack
python -I tools/pack_build.py check --pack output/dynamix.pack >verify.log
cat verify.log
grep -Fxq "wants: op1f_drum_engine_1, op1f_drum_voices_1, op1f_hold_1, op1f_level_10, op1f_log, op1f_page_hold, op1f_page_stand_in, op1f_paint_box, op1f_paint_mask, op1f_value_get, op1f_value_set" verify.log || { echo "Unreviewed imports. Check against firmware before release." >&2; exit 1; }
sha256sum output/dynamix.pack
cp output/dynamix.pack "$destination/dynamix.pack"
