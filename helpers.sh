set -eu
export PATH="/e/BichTools/ucrt64/bin:$PATH" TMP="$TMPDIR" TEMP="$TMPDIR"
python prepare_iio.py
gcc -O2 desktop/generator.c linux_gui/generate.c -lfftw3f -o bin/generator.exe
gcc -O2 desktop/test_tx.c -lhackrf -o bin/test_tx.exe
flags=(-O3 -DHAVE_SSE3 -DHAVE_SSE4_1 -msse4.1 -Inative/third_party/turbofec/include -IE:/BichUI -IE:/BichUI/ad linux_gui/pluto.c linux_gui/tx_time.c native/dsp.c native/empty.c native/third_party/turbofec/src/turbo_{dec,enc,rate_match}.c -lfftw3f -pthread -Wl,--stack,33554432)
gcc -shared -O2 -DLIBAD9361_EXPORTS -IE:/BichUI E:/BichUI/ad/ad9361_baseband_auto_rate.c bin/pluto/libiio.dll -o bin/pluto/libad9361.dll
gcc "${flags[@]}" bin/pluto/libad9361.dll bin/pluto/libiio.dll -o bin/pluto/pluto.exe
cp /e/BichTools/ucrt64/bin/{libfftw3f-3,libwinpthread-1,libgcc_s_seh-1}.dll bin/pluto/
gcc -DPLUTO_TEST linux_gui/test_pluto.c "${flags[@]}" -o E:/BichUI/test_pluto.exe
file="E:/BichUI/$RANDOM-test.cs8"
bin/generator.exe 63 174533 349066 "$file"
E:/BichUI/test_pluto.exe < "$file"
rm "$file"
