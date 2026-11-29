# libmag 0.1.0

MAG (MAKI02) の読み書きと旧MAKI (MAKI01A/B) の読み込みを行うCライブラリです。WindowsのPacked DIBとの相互変換にも対応します。

libmag本体、サンプル、テストおよび独自の関連文書は [MIT License](LICENSE) で配布します。

## 対応形式

| 形式 | 読み込み | 保存 |
|---|---|---|
| MAKI01A/B・8色 / 16色 | ○ | MAGに変換 |
| MAKI02・8色 / 16色 | ○ | ○ |
| MAKI02・256色 | ○ | ○ |
| Packed DIB・4bpp / 8bpp BI_RGB | ○ | ○ |

8色モードの格納形式は4bpp・16パレットです。旧MAKIを読み込んだ場合も共通の `MAGIMAGE` として扱い、保存時は常にMAKI02を生成します。拡張子ではなくシグネチャで読み込み形式を判定します。

## ビルド

- ソース組み込み：既存のC/C++プロジェクトに `mag.c` と `mag.h` を追加します。C90相当の構文と `stdint.h` を使用し、C++からも呼び出せます。
- Visual Studio 2010以降：`libmag.sln` を開きます。Win32/x64、`Debug` / `Release`（静的ライブラリ）、`DebugDLL` / `ReleaseDLL`（DLL）。出力先は `bin/<Platform>/<Configuration>/`。新しいVSでは必要に応じてツールセットを変更してください。DLL利用側は `LIBMAG_IMPORTS` を定義し、インポートライブラリをリンクします。
- Linux：`make` で `libmag.a`、`libmag.so`、`mag_test` とCLIサンプル3本を生成します。macOS等ではソース組み込みを想定しています（未検証）。

```sh
make
make test
make test-alloc  # GNU ld --wrap を使用する割り当て失敗試験
make sanitize    # ASan/UBSan
```

## 基本的な使い方

```c
#include <stdio.h>
#include "mag.h"

int main(void)
{
    MAGIMAGE *image = NULL;
    int result;

    result = mag_load("input.mag", &image);
    if (result != MAG_OK) {
        fprintf(stderr, "%s\n", mag_strerror(result));
        return 1;
    }

    printf("%u x %u, %u bpp\n",
           (unsigned)mag_get_width(image),
           (unsigned)mag_get_height(image),
           mag_get_bpp(image));

    result = mag_save("output.mag", image);
    mag_free_image(image);
    if (result != MAG_OK) {
        fprintf(stderr, "%s\n", mag_strerror(result));
        return 1;
    }
    return 0;
}
```

`mag_load()`、`mag_load_ex()`、`mag_save()` のファイル名は `fopen()` に渡せる文字列を指定します。Windowsでは通常ANSIコードページ（日本語環境ではCP932）です。Unicodeファイル名にはWindows専用の `mag_load_w()`、`mag_load_ex_w()`、`mag_save_w()` を使用し、UTF-16の `wchar_t` 文字列を直接渡してください。

### 破損画像の読み込み

通常の `mag_load` / `mag_load_memory` は破損データを読み込みません。破損を許容して表示する場合、次のように明示的に指定します。

```c
MAGIMAGE *image = NULL;
int result = mag_load_ex("input.mag", MAG_LOAD_RECOVER, &image);

if (result == MAG_OK || result == MAG_WARN_PARTIAL) {
    if (result == MAG_WARN_PARTIAL) {
        fprintf(stderr, "%s\n", mag_strerror(result));
    }
    /* Use image (possibly damaged). */
    mag_free_image(image);
}
```

### DIB・メモリ出力

`mag_to_dib` と `mag_save_memory` は、バッファをNULL、容量を0にして正確な必要サイズを取得できます。出力バッファは呼び出し側が確保・解放します。容量不足時は必要サイズを返し、バッファに書き込みません。

`mag_to_dib` は40バイトのBITMAPINFOHEADER、RGBQUADパレット、4バイト境界のボトムアップ画素を連続して出力します。BMPファイルヘッダーは含みません。表示範囲外の画素やMAG固有のメタデータ、画素の縦横比はDIBには反映されません。

### 画素・パレット・メモリ所有権

`MAGIMAGE` の解放は `mag_free_image` のみで行います。画素、パレット、生コメントの取得関数が返すポインタは借用です。解放しないでください。画素ポインタは `mag_set_position()` / `mag_set_header()` の成功後、生コメントのポインタは `mag_set_comment()` / `mag_set_comment_raw()` の成功後に取得し直してください。画素はトップダウン、4bppは上位ニブルが左側です。MAGの境界外画素も格納するため、行バイト数は `mag_get_stride`、表示範囲の開始位置（ドット単位）は `mag_get_pixel_offset` で取得してください。

ポインタ・容量の正当性は呼び出し側が保証してください。libmagはマルチスレッド環境で使用できますが、複数のスレッドから同じ画像を扱い、そのうち少なくとも一つが画像を変更する場合は、利用者側で排他制御を行ってください。

## サンプル

すべて `samples/` にあります。Visual Studioのソリューションにも含まれています。

| プログラム | 用途 |
|---|---|
| `mag2bmp` | MAG/MKIを4bppまたは8bpp BMPに変換 |
| `mag2mag` | MAGの再圧縮、MKIからMAGへの変換 |
| `maginfo` | 画像寸法、パレット数、座標、画面モード等の表示 |
| `magview` | Windows WinAPI簡易ビューア |

```sh
mag2bmp input.mag output.bmp
mag2bmp --recover damaged.mag recovered.bmp
mag2mag input.mki output.mag
maginfo input.mag
```

Windowsでは `magview.exe` を起動して File → Open、または `magview.exe input.mag` で画像を表示します。画像は等倍（200ラインフラグが立つ場合は縦のみ2倍）で描画し、ウィンドウを画像の表示寸法に合わせます。任意倍率の拡縮は行いません。画像が破損していた場合は、確認ダイアログで修復するかを選択できます。詳しくは [samples/README.md](samples/README.md) を参照してください。

## 制限事項

- 最大ファイルサイズ16MiB、画像幅・高さ各4096、表示画素数4,194,304、コメント64KiB、境界外を含む展開領域8MiB。形式そのものの上限ではなく、libmagのリソース制限です。
- MAGは標準パレット形式を対象とします。既知のMSX YJK（機種コード03h、機種依存フラグ44h）や、保持できない付加領域等は拒否します。すべての機種固有拡張を識別できることは保証しません。
- MAGの圧縮表現は決定的に再生成します。元ファイルとのバイナリ一致は保証しません。パディングは再生成し、署名直後等の短縮テキストは空白で補完します。コメントなしの31バイト固定部は従来どおり維持します。
- MAKI01A/Bは読み込み専用です。標準の640×400のほか、従来のブロック整列形状も互換拡張として受け入れます。旧MAKIの未知の拡張フラグは拒否します。
- 減色、RGB形式一般への変換、画像合成、アスペクト比補正付きDIB出力は行いません。
- ファイル保存は圧縮成功後に保存先を開きますが、書き込み・クローズ失敗時のアトミックな置換は保証しません。重要なファイルは別名へ保存してください。
- ファイルパスは呼び出し側で管理するものとします。信頼できないパスのサンドボックス、特殊ファイルの拒否、I/Oタイムアウト等は提供しません。

## 詳細な使い方

- [関数リファレンス](doc/libmag-function-reference-ja.md)

## ファイル形式の仕様書について

`doc` にあるファイル形式についての仕様書はlibmagで作成されたものではなく、本ライブラリのライセンスの適用対象外です。利用・配布条件は資料内の記載を参照してください。

## コードについて

libmagの実コードはChatGPTが作成し、ChatGPT自身がセキュリティ監査を行っています。このことを気にする場合は使用しないでください。
