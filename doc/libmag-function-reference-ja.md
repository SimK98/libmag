# libmag 関数リファレンス

対象：libmag Ver.0.1.0 RC6  
言語：C / C++  
ライセンス：MIT（libmag本体の配布条件は同梱の `LICENSE` を参照）

## 1. 概要

libmagは、MAG（MAKI02）の読み書きと旧MAKI（MAKI01A/B）の読み込みに対応したCライブラリです。ファイル形式は拡張子ではなく、ファイル先頭のシグネチャで判定します。8色・16色画像は4bpp、256色画像は8bppのインデックスカラー画像として扱います。旧MAKIを読み込んだ場合も、保存形式はMAGとなります。Packed DIBとの相互変換にも対応しています。

公開関数は `mag.h` に宣言されています。利用するソースファイルでこのヘッダーをインクルードしてください。静的ライブラリやDLLとして利用できるほか、既存のプロジェクトに `mag.c` を直接追加して使用することもできます。

ライブラリとサンプルには、Visual Studio 2010以降に対応したWin32/x64のプロジェクトが用意されています。WindowsでDLLを利用する場合は `LIBMAG_IMPORTS` を定義し、インポートライブラリをリンクします。DLLをビルドする場合は `LIBMAG_EXPORTS` を定義します。Windowsの呼び出し規約は `__cdecl`、C++からも利用できます（Cリンケージ）。初期化・終了関数は不要です。

ファイル名は `fopen()` に渡せる文字列で指定します。Windowsでワイド文字列を使用する場合は `mag_load_w()`、`mag_load_ex_w()`、`mag_save_w()` を使用してください。

### 目的別に使う関数

| 目的 | 主に使用する関数 | 参照先 |
|---|---|---|
| MAG/MKIを開いて保存 | `mag_load()` → `mag_save()` → `mag_free_image()` | [7.1](#71-ファイル読み込みとmagへの保存) |
| BMPを生成・GDIで表示 | `mag_load()` → `mag_to_dib()` | [4.6](#46-packed-dib形式)、[7.6](#76-dibへ変換しbmpとして保存) |
| メモリ上のデータを読み書き | `mag_load_memory()` / `mag_save_memory()` | [4.2](#42-メモリ出力の共通仕様) |
| 新規画像を作成 | `mag_create()`、`mag_get_pixels()`、`mag_get_palette()` | [7.3](#73-表示画素の読み書き)、[7.4](#74-パレットと文字列の編集) |
| 作者名やコメントを取得・編集 | `mag_get_user_name()` / `mag_get_comment()` と対応する設定関数 | [4.3](#43-文字列取得の共通仕様) |
| 破損画像の読み込み・修復 | `mag_load_ex()` / `mag_load_memory_ex()` | [4.4](#44-破損修復読み込み) |

読み込みや作成に成功した画像は、使用後に `mag_free_image()` を呼びます。メモリにMAGやDIBを出力する場合は、呼び出し側でバッファを確保・解放します。

## 2. 公開型・定数

```c
typedef struct MAGIMAGE MAGIMAGE;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} MAGCOLOR;

typedef struct {
    char machine_name[5];
    char user_name[19];
    uint8_t machine_code;
    uint8_t machine_flags;
    uint8_t screen_mode;
    uint16_t x_start;
    uint16_t y_start;
    uint16_t x_end;
    uint16_t y_end;
} MAGHEADER;
```

`MAGIMAGE` の内部構造は非公開です。画像の作成、操作、解放には公開関数を使用してください。

`MAGCOLOR` はRGB各成分を0～255で表します。MAGファイル内のGRB順とは異なります。

`MAGHEADER` はMAGのヘッダー情報を保持する構造体です。ファイル上のバイナリ構造とは異なります。終了座標（`x_end`、`y_end`）は表示範囲に含まれます。機種名と作者名は固定長で、NULL終端されていません。文字列として取得する場合は4.3節の取得関数を使用してください。コメントは専用の関数で取得・設定します。

| 定数 | 値 | 意味 |
|---|---:|---|
| `LIBMAG_VERSION_MAJOR` | 0 | メジャーバージョン |
| `LIBMAG_VERSION_MINOR` | 1 | マイナーバージョン |
| `LIBMAG_VERSION_PATCH` | 0 | パッチバージョン |
| `LIBMAG_VERSION_STRING` | `"0.1.0"` | バージョン文字列 |
| `MAG_LOAD_RECOVER` | 0x01 | 破損修復読み込みフラグ |
| `MAG_MODE_200LINES` | 0x01 | 縦長画素（横:縦=1:2） |
| `MAG_MODE_8COLORS` | 0x02 | 8色表示モード |
| `MAG_MODE_DIGITAL` | 0x04 | デジタルパレット指定 |
| `MAG_MODE_256COLORS` | 0x80 | 8bpp・256色パレット |
| `MAG_MAX_WIDTH` | 4096 | 最大表示幅 |
| `MAG_MAX_HEIGHT` | 4096 | 最大表示高さ |
| `MAG_MAX_PIXELS` | 4194304 | 最大表示画素数 |
| `MAG_MAX_FILE_SIZE` | 16777216 | ファイル・メモリ入出力上限（16 MiB） |
| `MAG_MAX_COMMENT_SIZE` | 65536 | コメント長上限（64 KiB、終端除く） |

画素バッファの上限は8 MiBです。画像を作成するときは、幅・高さ・総画素数のすべてが上限以内である必要があります。

8色モードでも画素は4bpp、パレットは16要素です。libmagは画素の上位ビットを除去したり、パレットを固定8色に置き換えたりしません。画素のビット深度は `mag_get_bpp()`、パレットの要素数は `mag_get_colors()` で取得できます。

libmagが解釈しないモードビットもそのまま保持します。MSXのYJKモード（機種コード3・機種フラグ0x44）には対応していません。なお、すべての特殊モードを判別できるわけではありません。

## 3. 戻り値・エラーコード

| 定数 | 値 | 意味 |
|---|---:|---|
| `MAG_OK` | 0 | 成功 |
| `MAG_WARN_PARTIAL` | 1 | 破損を検出したが画像を取得できた（部分読み込みまたは修復） |
| `MAG_ERR_ARGUMENT` | -1 | 引数または設定値が不正 |
| `MAG_ERR_OPEN` | -2 | ファイルを開けない |
| `MAG_ERR_READ` | -3 | ファイルの読み込み、サイズ取得、または読み込み後のクローズに失敗 |
| `MAG_ERR_WRITE` | -4 | ファイルの書き込み、または保存後のクローズに失敗 |
| `MAG_ERR_FORMAT` | -5 | MAG/MAKIとして認識できない |
| `MAG_ERR_UNSUPPORTED` | -6 | 未対応形式・モード・未知の付加領域 |
| `MAG_ERR_CORRUPTED` | -7 | ファイル構造または圧縮データの破損 |
| `MAG_ERR_MEMORY` | -8 | メモリ確保失敗 |
| `MAG_ERR_LIMIT` | -9 | サイズなどの上限を超過 |
| `MAG_ERR_BUFFER_TOO_SMALL` | -10 | 出力バッファ容量不足 |

結果をエラーコードで返す関数は、原則として0が成功、負の値がエラーです。読み込みオプションを指定できる関数では、1が返った場合も画像を取得できます。エラーコードに対応するメッセージは `mag_strerror()` で取得できます。

| 関数の種類 | 確認方法 |
|---|---|
| 通常の読み込み・保存・作成・設定など | `result == MAG_OK` なら成功 |
| `mag_load_ex()` / `mag_load_ex_w()` / `mag_load_memory_ex()` | `result >= 0` なら画像を取得。`MAG_WARN_PARTIAL` の場合は破損を通知 |
| 数値を取得する関数 | 値をそのまま利用する。0は有効値の場合がある |
| 文字列を取得する関数 | 戻り値が0、またはバッファ容量を超えていないか確認（4.3節） |
| ポインタを返す関数 | NULLを確認する。解放方法は4.1節を参照 |

## 4. 共通仕様

### 4.1 メモリ管理

新規画像を返す関数（`mag_load()`、`mag_load_ex()`、`mag_load_w()`、`mag_load_ex_w()`、`mag_load_memory()`、`mag_load_memory_ex()`、`mag_create()`、`mag_from_dib()`）には、NULLで初期化した `MAGIMAGE *` 型の変数のアドレスを渡します。読み込みや作成に失敗した場合、その変数にはNULLが格納されます。

**画像は `mag_free_image()` で解放してください。** 画素、パレット、コメントの内部データは画像とともに解放されるため、個別に `free()` しないでください。

```c
MAGIMAGE *image = NULL;
int result;

result = mag_load("input.mag", &image);
if (result == MAG_OK) {
    /* image を使用する */
}
mag_free_image(image);
image = NULL;
```

メモリの解放方法は次のとおりです。

| 対象 | 解放方法 | 注意点 |
|---|---|---|
| 読み込み・作成した `MAGIMAGE` | `mag_free_image()` |  |
| `mag_get_pixels*()`、`mag_get_palette*()` の戻り値 | 解放しない | 画像の内部領域 |
| `mag_get_comment_raw()` の戻り値 | 解放しない | 画像の内部領域 |
| `mag_save_memory()`、`mag_to_dib()` の出力先 | 呼び出し側で解放 | |
| `mag_load_memory*()`、`mag_from_dib()` の入力 | 呼び出し側で解放 | 関数から戻った後は解放してよい |

**画像を別の画像に置き換える場合**は、新しいポインタ変数に読み込み、成功した場合だけ古い画像を解放してください。読み込み関数は出力先のポインタを書き換えるだけで、以前の画像を解放しないためです。

```c
MAGIMAGE *next = NULL;
int result;

result = mag_load("next.mag", &next);
if (result == MAG_OK) {
    mag_free_image(image);
    image = next;
}
```

**その他の注意事項**

- 画像を解放した後は、その画像と内部ポインタを参照しないでください。
- 画像の設定を変更する関数は、エラーが発生した場合、変更前の状態を維持します。
- libmagはマルチスレッド環境で使用できます。ただし、複数のスレッドから同じ画像を扱い、そのうち少なくとも一つが画像を変更する場合は、利用者側で排他制御を行ってください。

### 4.2 メモリ出力の共通仕様

`mag_save_memory()` と `mag_to_dib()` は、呼び出し側で確保したメモリにデータを出力します。**必要サイズを問い合わせ、メモリを確保してからもう一度呼び出す**のが基本です。

以下はDIBを作成する例です（`image` は有効な画像とします）。MAGデータを得たい場合は関数名を `mag_save_memory` に置き換えてください。

```c
size_t size = 0;
void *buffer;
int result;

result = mag_to_dib(image, NULL, 0, &size);
if (result == MAG_OK) {
    buffer = malloc(size);
    if (buffer != NULL) {
        result = mag_to_dib(image, buffer, size, &size);
        if (result == MAG_OK) {
            /* buffer の size バイトを利用する */
        }
        free(buffer);
    } else {
        result = MAG_ERR_MEMORY;
    }
}
/* result が MAG_OK でなければエラーを処理する */
```

`malloc()` / `free()` を使用する場合は `<stdlib.h>` をインクルードしてください。

**注意事項**

- 必要サイズの取得時にもエラーが返る場合があります。必ず戻り値を確認してから確保してください。
- MAG形式での出力は圧縮処理を伴うため、画素値を変更するとサイズが変わる可能性があります。必要サイズを取得した後に画像を変更した場合は、サイズを取得し直してください。
- バッファの容量が不足している場合、データは書き込まれません。返された必要サイズで確保し直すか、エラーとして処理してください。
- ファイルへの保存だけなら `mag_save()` の方が簡単です。

**戻り値と出力サイズの詳細**（`written` は有効なポインタとする）

| `buffer` / `buffer_size` | 戻り値 | `*written` | 出力先 |
|---|---|---|---|
| NULL / 0 | `MAG_OK`（照会成功時） | 必要サイズ | 書き込まない |
| 非NULL / 十分な容量 | `MAG_OK` | 実際のサイズ | 完成データ |
| 非NULL / 容量不足 | `MAG_ERR_BUFFER_TOO_SMALL` | 必要サイズ | 変更しない |
| NULL / 0以外 | `MAG_ERR_ARGUMENT` | 0 | 書き込まない |
| その他の処理エラー | 負のエラーコード | 0 | 変更しない |

`written` 自体がNULLの場合は `MAG_ERR_ARGUMENT` です。圧縮やメモリ確保に失敗した場合は、容量不足とは別のエラーが返ることがあります。

### 4.3 文字列取得の共通仕様

**機種名・作者名の取得には決まった大きさのバッファを用意し、コメントの取得には長さに応じたバッファを確保します。** 文字列として取得するには `mag_get_machine_name()`、`mag_get_user_name()`、`mag_get_comment()` を使用してください。

#### 機種名・作者名を表示する

機種名は最大5バイト、作者名は最大19バイトです。取得時には終端のNULL文字が1バイト加わるため、次の大きさの配列を用意してください。

```c
char machine[6];
char author[20];

if (mag_get_machine_name(image, machine, sizeof(machine)) != 0 &&
    mag_get_user_name(image, author, sizeof(author)) != 0) {
    printf("Machine: %s\n", machine);
    printf("Author: %s\n", author);
}
```

例えば機種名を `PC98` に設定すると、末尾に空白が付いた `"PC98 "` として取得されます。表示時に空白が不要であれば、取得した文字列から取り除いてください。

libmagは文字コードを変換しません。日本語などを表示する場合は、必要に応じて表示環境に合った文字コードに変換してください。

#### 長さが分からないコメントを取得する

`mag_get_comment(image, NULL, 0)` で必要容量を取得できます。終端のNULL文字の分も含まれているので、さらに1を加える必要はありません。

```c
size_t size;
size_t required;
char *comment;

size = mag_get_comment(image, NULL, 0);
if (size != 0) {
    comment = (char *)malloc(size);
    if (comment != NULL) {
        required = mag_get_comment(image, comment, size);
        if (required != 0 && required <= size) {
            printf("Comment: %s\n", comment);
        }
        free(comment);
    }
}
```

コメントが空でも、終端のNULL文字が必要なため戻り値は1です。0は引数が不正であることを示します。必要サイズを取得した後にコメントを変更した場合は、サイズを取得し直してください。

#### バッファの大きさと戻り値

| 取得する情報 | 格納データの最大長 | 必要なバッファ容量 |
|---|---:|---:|
| 機種名 | 5バイト（固定長） | 6バイト |
| 作者名 | 19バイト（固定長） | 20バイト |
| コメント | 65,536バイト | コメント長 + 1（照会で取得） |

文字列を取得する関数は、実際にコピーしたバイト数ではなく、**終端のNULL文字を含む必要サイズ**を返します。バッファの容量が十分かどうかは `required != 0 && required <= capacity` で判定できます。

| 呼び出し条件 | 戻り値 | 出力内容 |
|---|---|---|
| `buffer == NULL, size == 0` | 必要容量 | サイズ照会のみ |
| 十分なバッファ | 必要容量 | 格納データと終端のNULL文字 |
| 容量不足 | 必要容量（渡した容量より大きい） | 文字列はコピーしない。容量が1バイト以上なら先頭にNULL文字を格納 |
| `buffer == NULL, size != 0` または画像がNULL | 0 | 書き込まない |

#### 文字列を設定するときの注意点

```c
int result;

result = mag_set_machine_name(image, "PC98");
if (result == MAG_OK) {
    result = mag_set_comment(image, "Sample image");
}
/* result を確認する */
```

- 上限は文字数ではなく**バイト数**です。日本語などのマルチバイト文字列では特に注意してください。上限を超える文字列を指定するとエラーになります。自動的な切り詰めは行いません。
- 文字コードの変換は行いません。他のMAGビューアで表示する場合は、そのビューアに合った文字コードの文字列を設定してください。
- 空のコメントを設定するには `mag_set_comment(image, "")` を使います。機種名・作者名に空文字列を設定すると、固定長領域全体が空白になります。
- `0x1A` はMAGのテキスト部の終端を示す値なので、設定値に含めることはできません。

#### 元のバイト列をそのまま扱いたい場合

コメントにNULL文字が含まれている場合も、バイト列として読み書きできます。取得には `mag_get_comment_raw()`、設定には `mag_set_comment_raw()` を使用します。

機種名・作者名の固定長領域をバイト列として操作したい場合は `mag_get_header()` / `mag_set_header()` を使用します。`MAGHEADER` の配列はNULL終端を保証しないので、そのまま `%s` に渡してはいけません。

MAGを読み込んで保存するときは、文字列を編集しなければ元の情報が保持されます。

### 4.4 破損修復読み込み

通常の読み込みでは、破損を検出するとエラーになります。`mag_load_ex()` に `MAG_LOAD_RECOVER` を指定すると、読み取れる部分を展開し、一部の破損については欠損した圧縮データを推定して修復します。

#### 破損が見つかった場合に修復を試みる

通常の読み込みで `MAG_ERR_CORRUPTED` が返った場合に限り、破損修復を試みる例です。アプリケーションで利用者に確認してから修復する場合は、再読み込みの前に確認処理を追加してください。

```c
MAGIMAGE *image = NULL;
int result;

result = mag_load("input.mag", &image);
if (result == MAG_ERR_CORRUPTED) {
    result = mag_load_ex("input.mag", MAG_LOAD_RECOVER, &image);
}

if (result < 0) {
    fprintf(stderr, "%s\n", mag_strerror(result));
} else {
    if (result == MAG_WARN_PARTIAL) {
        fprintf(stderr, "Warning: recovered image\n");
    }
    /* image を表示する */
    mag_free_image(image);
    image = NULL;
}
```

メモリ上のデータを読み込む場合は `mag_load_memory_ex()` を使用します。破損していても可能な範囲で読み込むのであれば、最初から `mag_load_ex()` に `MAG_LOAD_RECOVER` を指定して構いません。

#### 正常に読み込めたかどうかの判定

| 戻り値 | 画像を利用できるか | 呼び出し側の対応 |
|---|---|---|
| `MAG_OK` (0) | はい | 通常どおり利用する |
| `MAG_WARN_PARTIAL` (1) | はい | 破損が見つかったことを利用者に通知する |
| 負のエラーコード | いいえ（出力はNULL） | 読み込み失敗として処理する |

`mag_load_ex()` / `mag_load_ex_w()` / `mag_load_memory_ex()` では、`result != MAG_OK` をすべて失敗と扱わないでください。`MAG_WARN_PARTIAL` でも有効な画像が返ります。

#### 破損修復読み込みで取得した画像を保存する場合

破損修復読み込みで取得した画像は、元の画像を完全に復元できたとは限りません。

- 展開できなかった部分は色番号0です。パレットによっては黒以外の色になります。展開できた部分にも誤りが残る場合があります。
- 破損の警告は読み込み時の戻り値でのみ通知されます。画像から後で警告の有無を取得することはできません。必要ならアプリケーション側で警告状態を保持してください。
- 保存時には、現在の画素データを基に新しいMAGファイルを作成します。破損していたという情報は保存されません。破損ファイルに残っていた情報が失われている可能性もあるため、安易に元ファイルを上書きしないことを推奨します。

#### 修復できる範囲

| 異常 | 動作 |
|---|---|
| 圧縮データの欠損・不整合 | 読み取れる範囲で展開できる場合がある |
| MAGの末尾フラグの欠落（一部の破損パターン） | 残っている圧縮データと周辺画素を基に修復を試みる |
| ヘッダーやパレットの重大な破損 | 読み込み失敗 |
| 未対応形式・未知の付加領域、上限超過、I/Oエラー、メモリ不足 | 読み込み失敗 |

MAGでは1ワード、MAKIでは画素データ1バイト以上を展開できた場合に、警告付きで画像を返すことがあります。すべての画素を展開できた場合でも、圧縮データに不整合があれば `MAG_WARN_PARTIAL` を返します。

修復アルゴリズムの詳細は `docs/libmag-spec.md` を参照してください。

### 4.5 画素とパレットの配置

**GDIなどで表示するだけなら `mag_to_dib()` を使うのが簡単です。** 画素を直接編集する場合は、表示範囲外の画素も画素バッファに含まれる場合があることに注意してください。

| 知りたい情報 | 使用する関数 |
|---|---|
| 表示する画像の幅・高さ | `mag_get_width()` / `mag_get_height()` |
| 画素バッファの1行分のバイト数 | `mag_get_stride()` |
| 1行の先頭から最初の表示画素までのずれ | `mag_get_pixel_offset()`（画素単位） |
| バッファ全体のバイト数 | `mag_get_pixels_size()` |
| 4bppか8bppか | `mag_get_bpp()` |
| パレットの要素数 | `mag_get_colors()` |

MAGでは、部分セーブした画像の左右に表示範囲外の画素が含まれる場合があります。1行のバイト数は `width * bpp / 8` ではなく `mag_get_stride()` で取得してください。また、`mag_get_x()` は画面上の配置座標であって、行内のオフセットではありません。

例：4bpp、開始X=3、表示幅10の場合、画素バッファの1行は16画素（8バイト）です。

```text
格納画素番号 :  0  1  2 | 3  4  5  6  7  8  9 10 11 12 | 13 14 15
表示座標 x  :          | 0  1  2  3  4  5  6  7  8  9 |
                       ^ mag_get_pixel_offset() = 3
```

#### 画素の色番号を取得する

```c
const uint8_t *row;
size_t px;
unsigned int index;

/* image は有効で、x と y は表示範囲内の0起算座標とする */
row = mag_get_pixels_const(image) + (size_t)y * mag_get_stride(image);
px = (size_t)x + mag_get_pixel_offset(image);

if (mag_get_bpp(image) == 8) {
    index = row[px];
} else if (px & 1u) {
    index = row[px / 2] & 0x0fu;
} else {
    index = row[px / 2] >> 4;
}
```

RGB値が必要なら `mag_get_palette_const(image)[index]` を参照します。画素の書き換え例は [7.3 表示画素の読み書き](#73-表示画素の読み書き) を参照してください。

- 画素は上の行から順に格納されます。4bppは1バイトに2画素（上位ニブルが左）、8bppは1バイトに1画素です。
- 8色モードでも4bppで、パレットは16要素です。
- RGB値が同じでも、色番号が異なることに意味がある画像があります。元の情報を保持する場合は色番号を統合しないでください。
- `mag_set_position()` または `mag_set_header()` で開始座標を変更すると、画素バッファが再確保される場合があります。座標変更後は画素ポインタ・ストライド・画素オフセットを取得し直してください。

**画素バッファの配置の計算方法（参考）**：圧縮グループの画素数 `g = 32 / bpp`、左端 `left = (x_start / g) * g`、右端の次の座標 `right = (x_end / g + 1) * g`、ストライド `(right - left) / (8 / bpp)`、オフセット `x_start - left` です。通常は自分で計算せず、上記の取得関数を利用してください。

### 4.6 Packed DIB形式

**WindowsのGDIで画像を表示する場合や、BMPファイルを作成する場合は `mag_to_dib()` を使用します。** 出力はBMPファイルそのものではなく、次の3領域を連結したPacked DIBです。

```text
[ BITMAPINFOHEADER (40 bytes) ][ RGBQUAD palette ][ pixel data ]
```

GDIへ渡す場合、ヘッダーの先頭を `BITMAPINFO` として扱い、画素データの開始位置は `40 + mag_get_colors(image) * 4` バイト先です。メモリ確保とサイズ照会は4.2節の例のとおりです。

- BMPに保存する場合は、先頭に14バイトのBMPファイルヘッダーを追加してください。具体例は [7.6 DIBへ変換しBMPとして保存](#76-dibへ変換しbmpとして保存) および `samples/mag2bmp.c` にあります。
- BMPを入力する場合も、BMP全体をそのまま `mag_from_dib()` に渡さないでください。ファイルヘッダーや画素オフセットを検査し、対応するDIB構造として用意してください。単に先頭14バイトを飛ばせばよいとは限りません。
- 対応するのは4bpp・8bppの無圧縮インデックスカラーDIBのみです。24bppや32bppからの減色は呼び出し側で行ってください。
- MAG固有のメタデータ・表示範囲外の画素を残したい場合はMAGのまま保存してください。DIBを介した変換では失われます。

#### 縦長画素の表示

DIBの幅と高さは元の表示範囲の画素数です。`MAG_MODE_200LINES` が設定されている画像を本来の縦横比で表示するには、DIBの画素データを変更せず描画先の高さだけを2倍にしてください。

```c
uint32_t display_height = mag_get_height(image);

if (mag_get_screen_mode(image) & MAG_MODE_200LINES) {
    display_height *= 2;
}
```

#### 対応するDIBの詳細

| 項目 | 仕様 |
|---|---|
| ヘッダー | BITMAPINFOHEADER（40バイト、LE） |
| 圧縮 | BI_RGB（0） |
| 色深度・プレーン数 | 4bpp / 8bpp、1プレーン |
| パレット | RGBQUAD（B, G, R, 予約） |
| 行境界 | 4バイト |
| 出力向き | ボトムアップ（正の高さ） |
| 入力向き | トップダウン・ボトムアップ両方 |

出力は全パレット（16または256要素）を含み、`biClrUsed` は全要素数、`biSizeImage` は画素データのバイト数です。予約フィールド、行末のパディング、未使用のニブルには0を設定します。DIBストライドは `((width * bpp + 31) / 32) * 4`、総サイズは `40 + colors * 4 + stride * height` です。

入力DIBの `biClrUsed` が0の場合は、ビット深度に応じた最大数のパレット要素があるものとして扱います。パレットの要素数が最大数より少ない場合は残りを黒で補います。ただし、入力画像の画素が存在しないパレット要素を参照している場合はエラーになります。`biSizeImage` は0でも構いません。0以外の場合は計算上の画素データサイズと一致している必要があります。入力の行パディング・予約バイト・余分なニブルは取り込みません。40バイト以外のヘッダーやRLE圧縮は非対応です。

MAGからDIBへの変換では表示画素とパレットを保持しますが、座標・文字列・画面モード・表示範囲外の画素は引き継ぎません。DIBからMAGへの変換では開始座標0、既定のメタデータ、表示範囲外の画素0となります。減色・拡縮・縦長画素補正は行いません。

## 5. 関数一覧

**ファイル・メモリ入出力**：[`mag_load()`](#mag_load) / [`mag_load_ex()`](#mag_load_ex) / [`mag_load_memory()`](#mag_load_memory) / [`mag_load_memory_ex()`](#mag_load_memory_ex) / [`mag_save()`](#mag_save) / [`mag_save_memory()`](#mag_save_memory)

**Windows専用ファイル入出力**：[`mag_load_w()`](#mag_load_w) / [`mag_load_ex_w()`](#mag_load_ex_w) / [`mag_save_w()`](#mag_save_w)

**画像生成・解放**：[`mag_create()`](#mag_create) / [`mag_free_image()`](#mag_free_image)

**画像情報**：[`mag_get_width()`](#mag_get_width) / [`mag_get_height()`](#mag_get_height) / [`mag_get_bpp()`](#mag_get_bpp) / [`mag_get_colors()`](#mag_get_colors) / [`mag_get_x()`](#mag_get_x) / [`mag_get_y()`](#mag_get_y) / [`mag_get_stride()`](#mag_get_stride) / [`mag_get_pixels_size()`](#mag_get_pixels_size) / [`mag_get_pixel_offset()`](#mag_get_pixel_offset)

**機種情報・座標**：[`mag_get_machine_code()`](#mag_get_machine_code) / [`mag_get_machine_flags()`](#mag_get_machine_flags) / [`mag_get_screen_mode()`](#mag_get_screen_mode) / [`mag_set_machine_code()`](#mag_set_machine_code) / [`mag_set_machine_flags()`](#mag_set_machine_flags) / [`mag_set_screen_mode()`](#mag_set_screen_mode) / [`mag_set_position()`](#mag_set_position)

**文字列情報**：[`mag_get_machine_name()`](#mag_get_machine_name) / [`mag_get_user_name()`](#mag_get_user_name) / [`mag_get_comment()`](#mag_get_comment) / [`mag_set_machine_name()`](#mag_set_machine_name) / [`mag_set_user_name()`](#mag_set_user_name) / [`mag_set_comment()`](#mag_set_comment)

**画素・パレット**：[`mag_get_pixels()`](#mag_get_pixels) / [`mag_get_pixels_const()`](#mag_get_pixels_const) / [`mag_get_palette()`](#mag_get_palette) / [`mag_get_palette_const()`](#mag_get_palette_const)

**ヘッダー・コメントの詳細操作**：[`mag_get_header()`](#mag_get_header) / [`mag_set_header()`](#mag_set_header) / [`mag_get_comment_raw()`](#mag_get_comment_raw) / [`mag_set_comment_raw()`](#mag_set_comment_raw)

**DIB変換**：[`mag_to_dib()`](#mag_to_dib) / [`mag_from_dib()`](#mag_from_dib)

**エラー情報**：[`mag_strerror()`](#mag_strerror)

## 6. 関数詳細

関数の宣言は `mag.h` に記載されています。`MAG_API` と `MAG_CALL` の定義はビルド環境によって異なります。

### ファイル・メモリ入出力

`const char *` 型のファイル名は `fopen()` と同じ文字コードで指定します。Windowsでは通常、ANSIコードページ（日本語環境ではCP932）が使用されます。Windows専用のワイド文字版にはUTF-16のファイル名を指定します。

#### mag_load

ファイルからMAGまたはMAKIを読み込む。破損を検出した場合はエラーを返す。

```c
MAG_API int MAG_CALL mag_load(const char *filename, MAGIMAGE **image);
```

**引数**

- `filename`：入力ファイル名。
- `image`：新規画像を受け取るポインタのアドレス。

**戻り値**：成功時は `MAG_OK`、失敗時は負のエラーコード（`*image` はNULL）。

**補足**：破損した画像も読み込みたい場合は `mag_load_ex()` を使用します。

#### mag_load_w

ワイド文字のファイル名を指定してMAGまたはMAKIを読み込む（Windows専用）。

```c
MAG_API int MAG_CALL mag_load_w(const wchar_t *filename, MAGIMAGE **image);
```

**引数**

- `filename`：UTF-16の入力ファイル名。
- `image`：新規画像を受け取るポインタのアドレス。

**戻り値**：`mag_load()` と同じ。

#### mag_load_ex

読み込みオプションを指定してMAGまたはMAKIファイルを読み込む。

```c
MAG_API int MAG_CALL mag_load_ex(const char *filename, unsigned int flags, MAGIMAGE **image);
```

**引数**

- `filename`：入力ファイル名。
- `flags`：0（通常読み込み）または `MAG_LOAD_RECOVER`（破損修復読み込み）。
- `image`：新規画像を受け取るポインタのアドレス。

**戻り値**：`MAG_OK` は成功、`MAG_WARN_PARTIAL` は破損を検出したものの画像を取得できたことを示す。負の値は失敗（`*image` はNULL）。

**補足**：`MAG_LOAD_RECOVER` の使い方は4.4節を参照してください。

#### mag_load_ex_w

ワイド文字のファイル名と読み込みオプションを指定してMAGまたはMAKIを読み込む（Windows専用）。

```c
MAG_API int MAG_CALL mag_load_ex_w(const wchar_t *filename, unsigned int flags, MAGIMAGE **image);
```

**引数**

- `filename`：UTF-16の入力ファイル名。
- `flags`：0（通常読み込み）または `MAG_LOAD_RECOVER`（破損修復読み込み）。
- `image`：新規画像を受け取るポインタのアドレス。

**戻り値**：`mag_load_ex()` と同じ。

#### mag_load_memory

メモリ上のMAGまたはMAKIを読み込む。破損を検出した場合はエラーを返す。

```c
MAG_API int MAG_CALL mag_load_memory(const void *data, size_t size, MAGIMAGE **image);
```

**引数**

- `data`：入力ファイル全体へのポインタ。NULL不可。
- `size`：入力バイト数。
- `image`：新規画像を受け取るポインタのアドレス。

**戻り値**：成功時は `MAG_OK`、失敗時は負のエラーコード（`*image` はNULL）。

#### mag_load_memory_ex

読み込みオプションを指定してメモリ上のMAGまたはMAKIを読み込む。

```c
MAG_API int MAG_CALL mag_load_memory_ex(
    const void *data,
    size_t size,
    unsigned int flags,
    MAGIMAGE **image);
```

**引数**

- `data`：入力ファイル全体へのポインタ。NULL不可。
- `size`：入力バイト数。
- `flags`：0（通常読み込み）または `MAG_LOAD_RECOVER`（破損修復読み込み）。
- `image`：新規画像を受け取るポインタのアドレス。

**戻り値**：`MAG_OK` は成功、`MAG_WARN_PARTIAL` は破損を検出したものの画像を取得できたことを示す。負の値は失敗（`*image` はNULL）。

**補足**：破損修復読み込みについては4.4節を参照してください。

#### mag_save

画像をMAG（MAKI02）ファイルとして保存する。

```c
MAG_API int MAG_CALL mag_save(const char *filename, const MAGIMAGE *image);
```

**引数**

- `filename`：出力ファイル名。
- `image`：有効な画像オブジェクト。

**戻り値**：成功時は `MAG_OK`。失敗時は `MAG_ERR_ARGUMENT`、`MAG_ERR_UNSUPPORTED`、`MAG_ERR_LIMIT`、`MAG_ERR_MEMORY`、`MAG_ERR_OPEN`、`MAG_ERR_WRITE` 等。

**補足**：既存ファイルは上書きされます。圧縮に失敗した場合は既存ファイルを変更しませんが、書き込み失敗時は途中までのファイルが残る場合があります。

#### mag_save_w

ワイド文字のファイル名を指定してMAGを保存する（Windows専用）。

```c
MAG_API int MAG_CALL mag_save_w(const wchar_t *filename, const MAGIMAGE *image);
```

**引数**

- `filename`：UTF-16の出力ファイル名。
- `image`：保存する画像。

**戻り値**：`mag_save()` と同じ。

#### mag_save_memory

MAGを呼び出し側のメモリへ出力する。または必要サイズを照会する。

```c
MAG_API int MAG_CALL mag_save_memory(
    const MAGIMAGE *image,
    void *buffer,
    size_t buffer_size,
    size_t *written);
```

**引数**

- `image`：有効な画像オブジェクト。
- `buffer`：出力先のバッファ。NULLと容量0を指定すると必要サイズを取得できる。
- `buffer_size`：出力容量（バイト）。
- `written`：必要サイズまたは実際の出力サイズを受け取るポインタ（NULL不可）。

**戻り値**：成功時は `MAG_OK`。バッファの容量が不足している場合は `MAG_ERR_BUFFER_TOO_SMALL`、その他は負のエラーコード。

**補足**：サイズ照会と出力の手順は4.2節を参照してください。

### 画像生成・解放

#### mag_create

指定サイズの新規画像を作成する。

```c
MAG_API int MAG_CALL mag_create(
    uint32_t width,
    uint32_t height,
    unsigned int bpp,
    MAGIMAGE **image);
```

**引数**

- `width`：表示幅（画素）。1以上。
- `height`：表示高さ（画素）。1以上。
- `bpp`：画素のビット深度。4 または 8。
- `image`：新規画像を受け取るポインタのアドレス。

**戻り値**：成功時は `MAG_OK`、失敗時は負のエラーコード（`*image` はNULL）。幅・高さが0、またはbppが不正な場合は `MAG_ERR_ARGUMENT`、上限超過は `MAG_ERR_LIMIT`、メモリ確保に失敗した場合は `MAG_ERR_MEMORY`。

**補足**：開始座標は(0,0)、全画素は色番号0、パレットはすべて黒で初期化されます。機種名は `PC98 `、作者名は空白、コメントなし、機種コード・フラグは0です。画面モードは4bppで0x00、8bppで0x80です。作成後に幅・高さ・bppは変更できません。

#### mag_free_image

画像と、それに付随する内部データを解放する。

```c
MAG_API void MAG_CALL mag_free_image(MAGIMAGE *image);
```

**引数**

- `image`：解放する画像。NULLも指定可。

**戻り値**：なし（`void`）。

### 画像情報

#### mag_get_width

表示範囲の幅を取得する。

```c
MAG_API uint32_t MAG_CALL mag_get_width(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：幅（画素数）。`image` がNULLの場合は0。

**補足**：左右の表示範囲外の画素は含みません。

#### mag_get_height

表示範囲の高さを取得する。

```c
MAG_API uint32_t MAG_CALL mag_get_height(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：高さ（ライン数）。`image` がNULLの場合は0。

**補足**：200ラインフラグが立っていても高さは2倍になりません。

#### mag_get_bpp

画素のビット深度を取得する。

```c
MAG_API unsigned int MAG_CALL mag_get_bpp(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：4 または 8。`image` がNULLの場合は0。

**補足**：8色モードでも4を返します。

#### mag_get_colors

パレットの要素数を取得する。

```c
MAG_API unsigned int MAG_CALL mag_get_colors(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：16 または 256。`image` がNULLの場合は0。

**補足**：実際に使用している色数ではなく、パレットの要素数です。8色モードでも16を返します。

#### mag_get_x

表示開始X座標を取得する。

```c
MAG_API uint16_t MAG_CALL mag_get_x(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：0～65535のX座標。`image` がNULLの場合は0。

**補足**：元の画面上の配置座標です。画素バッファ内の位置には `mag_get_pixel_offset()` を使用します。

#### mag_get_y

表示開始Y座標を取得する。

```c
MAG_API uint16_t MAG_CALL mag_get_y(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：0～65535のY座標。`image` がNULLの場合は0。

**補足**：元の画面上の配置座標です。画素バッファの行番号は0から始まります。

#### mag_get_stride

画素バッファの1行分のバイト数を取得する。

```c
MAG_API size_t MAG_CALL mag_get_stride(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：1行分のバイト数（ストライド）。`image` がNULLの場合は0。

**補足**：左右の表示範囲外の画素を含みます。画素のアクセス方法は4.5節を参照してください。

#### mag_get_pixels_size

画素バッファの全バイト数を取得する。

```c
MAG_API size_t MAG_CALL mag_get_pixels_size(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：画素バッファのバイト数。`image` がNULLの場合は0。

**補足**：左右の表示範囲外の画素を含みます。`mag_get_stride()` × `mag_get_height()` に相当します。

#### mag_get_pixel_offset

各行の先頭から最初の表示画素までのオフセットを取得する。

```c
MAG_API unsigned int MAG_CALL mag_get_pixel_offset(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：画素単位のオフセット（4bppで0～7、8bppで0～3）。`image` がNULLの場合は0。

**補足**：表示範囲内のX座標にこの値を加えて格納画素を参照します（4.5節）。

### 機種情報・座標

#### mag_get_machine_code

機種コードを取得する。

```c
MAG_API uint8_t MAG_CALL mag_get_machine_code(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：ヘッダーに記録されている8ビットの値。`image` がNULLの場合は0。

#### mag_get_machine_flags

機種依存フラグを取得する。

```c
MAG_API uint8_t MAG_CALL mag_get_machine_flags(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：ヘッダーに記録されている8ビットの値。`image` がNULLの場合は0。

**補足**：フラグの意味は機種コードによって異なります。

#### mag_get_screen_mode

スクリーンモードを取得する。

```c
MAG_API uint8_t MAG_CALL mag_get_screen_mode(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：ヘッダーに記録されている8ビットの値。`image` がNULLの場合は0。

**補足**：モードビットの定義は2章を参照してください。

#### mag_set_machine_code

機種コードを設定する。

```c
MAG_API int MAG_CALL mag_set_machine_code(MAGIMAGE *image, uint8_t code);
```

**引数**

- `image`：有効な画像オブジェクト。
- `code`：設定する8ビットの値。

**戻り値**：成功時は `MAG_OK`。`image` がNULLの場合は `MAG_ERR_ARGUMENT`、未対応の組み合わせは `MAG_ERR_UNSUPPORTED`。

**補足**：機種コードを変更しても画素データは変換されません。機種フラグとの組み合わせによっては `MAG_ERR_UNSUPPORTED` になります。

#### mag_set_machine_flags

機種依存フラグを設定する。

```c
MAG_API int MAG_CALL mag_set_machine_flags(MAGIMAGE *image, uint8_t flags);
```

**引数**

- `image`：有効な画像オブジェクト。
- `flags`：設定する8ビットの値。

**戻り値**：成功時は `MAG_OK`。`image` がNULLの場合は `MAG_ERR_ARGUMENT`、未対応の組み合わせは `MAG_ERR_UNSUPPORTED`。

**補足**：機種コードとの組み合わせによっては `MAG_ERR_UNSUPPORTED` になります。

#### mag_set_screen_mode

スクリーンモードを設定する。

```c
MAG_API int MAG_CALL mag_set_screen_mode(MAGIMAGE *image, uint8_t mode);
```

**引数**

- `image`：有効な画像オブジェクト。
- `mode`：設定する8ビットの値。

**戻り値**：成功時は `MAG_OK`。引数が不正、またはビット深度の変更を指定した場合は `MAG_ERR_ARGUMENT`、既知の未対応モードなら `MAG_ERR_UNSUPPORTED` 等。

**補足**：現在のモードを `mag_get_screen_mode()` で取得し、変更したいビットだけを書き換えると他のモード情報を保持できます。4bppと8bppの切り替えはできません。画素の変換・拡縮は行いません。

#### mag_set_position

表示開始座標を変更する。

```c
MAG_API int MAG_CALL mag_set_position(MAGIMAGE *image, uint16_t x, uint16_t y);
```

**引数**

- `image`：有効な画像オブジェクト。
- `x`：新しい開始X座標。
- `y`：新しい開始Y座標。

**戻り値**：成功時は `MAG_OK`。引数が不正、または終了座標が65535を超える場合は `MAG_ERR_ARGUMENT`、メモリ確保に失敗した場合は `MAG_ERR_MEMORY` 等。

**補足**：幅・高さ・bppは変わりません。画素オフセットまたはストライドが変わる場合は表示画素を再配置し、表示範囲外の画素を色番号0にします。このとき以前の画素ポインタは無効になるため、呼び出し後は画素ポインタ・ストライド・画素オフセットを取得し直してください。

### 文字列情報

#### mag_get_machine_name

機種名を呼び出し側バッファにコピーする。

```c
MAG_API size_t MAG_CALL mag_get_machine_name(const MAGIMAGE *image, char *buffer, size_t size);
```

**引数**

- `image`：有効な画像オブジェクト。
- `buffer`：コピー先のバッファ。NULLと容量0を指定すると必要サイズを取得できる。
- `size`：バッファ容量（バイト）。

**戻り値**：必要サイズ（終端のNULL文字を含む）は6バイト。`image` がNULL、または `buffer` がNULLで `size` が0以外の場合は0。

**補足**：通常は `char machine[6];` を用意します（4.3節）。

#### mag_get_user_name

作者名を呼び出し側バッファにコピーする。

```c
MAG_API size_t MAG_CALL mag_get_user_name(const MAGIMAGE *image, char *buffer, size_t size);
```

**引数**

- `image`：有効な画像オブジェクト。
- `buffer`：コピー先のバッファ。NULLと容量0を指定すると必要サイズを取得できる。
- `size`：バッファ容量（バイト）。

**戻り値**：必要サイズ（終端のNULL文字を含む）は20バイト。`image` がNULL、または `buffer` がNULLで `size` が0以外の場合は0。

**補足**：通常は `char author[20];` を用意します（4.3節）。

#### mag_get_comment

コメントを呼び出し側バッファにコピーする。

```c
MAG_API size_t MAG_CALL mag_get_comment(const MAGIMAGE *image, char *buffer, size_t size);
```

**引数**

- `image`：有効な画像オブジェクト。
- `buffer`：コピー先のバッファ。NULLと容量0を指定すると必要サイズを取得できる。
- `size`：バッファ容量（バイト）。

**戻り値**：必要サイズ（終端のNULL文字を含む）はコメントのバイト数 + 1。`image` がNULL、または `buffer` がNULLで `size` が0以外の場合は0。

**補足**：`mag_get_comment(image, NULL, 0)` で必要容量を取得してからバッファを確保します（4.3節）。

#### mag_set_machine_name

機種名を設定する。

```c
MAG_API int MAG_CALL mag_set_machine_name(MAGIMAGE *image, const char *name);
```

**引数**

- `image`：有効な画像オブジェクト。
- `name`：NULL終端文字列。最大5バイト（終端を除く）。

**戻り値**：成功時は `MAG_OK`。引数がNULL、または文字列に0x1Aが含まれる場合は `MAG_ERR_ARGUMENT`、長さが上限を超える場合は `MAG_ERR_LIMIT`。

**補足**：例：`mag_set_machine_name(image, "PC98")`。5バイト未満なら残りを空白で埋めます。

#### mag_set_user_name

作者名を設定する。

```c
MAG_API int MAG_CALL mag_set_user_name(MAGIMAGE *image, const char *name);
```

**引数**

- `image`：有効な画像オブジェクト。
- `name`：NULL終端文字列。最大19バイト（終端を除く）。

**戻り値**：成功時は `MAG_OK`。引数がNULL、または文字列に0x1Aが含まれる場合は `MAG_ERR_ARGUMENT`、長さが上限を超える場合は `MAG_ERR_LIMIT`。

**補足**：19バイト未満なら残りを空白で埋めます。

#### mag_set_comment

コメントを設定する。

```c
MAG_API int MAG_CALL mag_set_comment(MAGIMAGE *image, const char *comment);
```

**引数**

- `image`：有効な画像オブジェクト。
- `comment`：NULL終端文字列。最大65,536バイト（終端を除く）。

**戻り値**：成功時は `MAG_OK`。引数がNULL、または文字列に0x1Aが含まれる場合は `MAG_ERR_ARGUMENT`、長さが上限を超える場合は `MAG_ERR_LIMIT`、メモリ確保に失敗した場合は `MAG_ERR_MEMORY`。

**補足**：空文字列 `""` を指定するとコメントを削除します。NULL文字を含むバイト列を設定する場合は `mag_set_comment_raw()` を使用します。

### 画素・パレット

#### mag_get_pixels

編集可能な画素バッファを取得する。

```c
MAG_API uint8_t *MAG_CALL mag_get_pixels(MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：内部の画素バッファへのポインタ（`uint8_t *`）。`image` がNULLの場合はNULL。

**補足**：画素へのアクセス方法は4.5節・7.3節を参照してください。`mag_set_position()` または `mag_set_header()` で座標を変更するとバッファが再確保される場合があるため、座標変更後はポインタを取得し直してください。

#### mag_get_pixels_const

読み取り専用の画素バッファを取得する。

```c
MAG_API const uint8_t *MAG_CALL mag_get_pixels_const(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：内部の画素バッファへの読み取り専用ポインタ（`const uint8_t *`）。`image` がNULLの場合はNULL。

**補足**：画素の配置およびポインタが無効になる条件は `mag_get_pixels()` と同じです。

#### mag_get_palette

編集可能なパレット配列を取得する。

```c
MAG_API MAGCOLOR *MAG_CALL mag_get_palette(MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：内部のパレット配列へのポインタ（`MAGCOLOR *`）。`image` がNULLの場合はNULL。

**補足**：要素数は `mag_get_colors()` で取得します。RGB成分を書き換えることで、色番号を変えずに画像の色を変更できます。

#### mag_get_palette_const

読み取り専用のパレット配列を取得する。

```c
MAG_API const MAGCOLOR *MAG_CALL mag_get_palette_const(const MAGIMAGE *image);
```

**引数**

- `image`：有効な画像オブジェクト。

**戻り値**：内部のパレット配列への読み取り専用ポインタ（`const MAGCOLOR *`）。`image` がNULLの場合はNULL。

**補足**：要素数は `mag_get_colors()` で取得します。

### ヘッダー・コメントの詳細操作

#### mag_get_header

画像のヘッダー情報を `MAGHEADER` にコピーする。

```c
MAG_API int MAG_CALL mag_get_header(const MAGIMAGE *image, MAGHEADER *header);
```

**引数**

- `image`：有効な画像オブジェクト。
- `header`：コピー先の `MAGHEADER`。

**戻り値**：成功時は `MAG_OK`。引数がNULLの場合は `MAG_ERR_ARGUMENT`。

**補足**：機種名・作者名の固定長配列はNULL終端されません。コメントは含みません。

#### mag_set_header

`MAGHEADER` を使って画像のヘッダー情報をまとめて設定する。

```c
MAG_API int MAG_CALL mag_set_header(MAGIMAGE *image, const MAGHEADER *header);
```

**引数**

- `image`：有効な画像オブジェクト。
- `header`：設定する `MAGHEADER` への読み取り専用ポインタ。

**戻り値**：成功時は `MAG_OK`。設定値が不正な場合は `MAG_ERR_ARGUMENT`、未対応モードは `MAG_ERR_UNSUPPORTED`、上限超過は `MAG_ERR_LIMIT`、メモリ確保に失敗した場合は `MAG_ERR_MEMORY`。

**補足**：`mag_get_header()` で現在の情報を取得し、変更するメンバーだけを書き換えてから渡します。幅・高さ・bppは変更できません。座標を変更する場合は `mag_set_position()` と同じ画素の再配置が行われます。固定長文字列に0x1Aは指定できません。コメントは変更しません。

#### mag_get_comment_raw

コメントのバイト列へのポインタと、その長さを取得する。

```c
MAG_API const void *MAG_CALL mag_get_comment_raw(const MAGIMAGE *image, size_t *size);
```

**引数**

- `image`：有効な画像オブジェクト。
- `size`：コメントのバイト数を受け取るポインタ（NULL不可）。

**戻り値**：内部のコメントデータへのポインタ（`const void *`）。コメントが空の場合や引数が不正な場合はNULL。`size` が有効な場合、コメントが空または `image` がNULLなら `*size` に0を格納する。

**補足**：終端のNULL文字は付加されません。`*size` バイトのデータとして扱ってください。`mag_set_comment()` または `mag_set_comment_raw()` が成功すると、それ以前のコメントポインタは無効になります。

#### mag_set_comment_raw

バイト数を指定してコメントを設定する。

```c
MAG_API int MAG_CALL mag_set_comment_raw(MAGIMAGE *image, const void *data, size_t size);
```

**引数**

- `image`：有効な画像オブジェクト。
- `data`：コピー元のバイト列。サイズ0の場合のみNULL可。
- `size`：コピーするバイト数（最大65,536）。

**戻り値**：成功時は `MAG_OK`。引数が不正、またはバイト列に0x1Aが含まれる場合は `MAG_ERR_ARGUMENT`、上限超過は `MAG_ERR_LIMIT`、メモリ確保に失敗した場合は `MAG_ERR_MEMORY`。

**補足**：NULL文字を含むコメントを設定できます。指定したバイト列はコピーされます。サイズ0でコメントを削除します。

### DIB変換

#### mag_to_dib

画像をPacked DIBへ変換する。または必要サイズを照会する。

```c
MAG_API int MAG_CALL mag_to_dib(
    const MAGIMAGE *image,
    void *buffer,
    size_t buffer_size,
    size_t *written);
```

**引数**

- `image`：有効な画像オブジェクト。
- `buffer`：出力先のバッファ。NULLと容量0を指定すると必要サイズを取得できる。
- `buffer_size`：出力容量（バイト）。
- `written`：必要サイズまたは実際の出力サイズを受け取るポインタ（NULL不可）。

**戻り値**：成功時は `MAG_OK`。バッファの容量が不足している場合は `MAG_ERR_BUFFER_TOO_SMALL`、その他の失敗時は負のエラーコード。

**補足**：出力形式は4.6節、サイズ照会と出力の手順は4.2節を参照してください。

#### mag_from_dib

Packed DIBから新規画像を生成する。

```c
MAG_API int MAG_CALL mag_from_dib(const void *dib, size_t dib_size, MAGIMAGE **image);
```

**引数**

- `dib`：Packed DIBの先頭。NULL不可。
- `dib_size`：入力バイト数。
- `image`：新規画像を受け取るポインタのアドレス。

**戻り値**：成功時は `MAG_OK`、失敗時は負のエラーコード（`*image` はNULL）。

**補足**：対応するDIB形式は4.6節を参照してください。MAG固有の情報は `mag_create()` と同じ初期値になります。

### エラー情報

#### mag_strerror

エラーコードや警告に対応する英語のメッセージを取得する。

```c
MAG_API const char *MAG_CALL mag_strerror(int error);
```

**引数**

- `error`：戻り値・エラーコード。

**戻り値**：NULL終端されたメッセージへのポインタ（`const char *`）。解放は不要。未定義の値には `Unknown error` を返す。

**補足**：例えば `fprintf(stderr, "%s\n", mag_strerror(result));` として使用します。

## 7. 使用例

### 7.1 ファイル読み込みとMAGへの保存

入力がMAGでもMAKIでも、同じ手順でMAGファイルとして保存できます。

```c
#include <stdio.h>
#include "mag.h"

int main(int argc, char **argv)
{
    MAGIMAGE *image = NULL;
    int result;

    if (argc != 3) {
        fprintf(stderr, "Usage: magcopy input output.mag\n");
        return 1;
    }
    result = mag_load(argv[1], &image);
    if (result == MAG_OK) {
        printf("%u x %u, %u bpp\n",
               (unsigned)mag_get_width(image),
               (unsigned)mag_get_height(image),
               mag_get_bpp(image));
        result = mag_save(argv[2], image);
    }
    mag_free_image(image);
    if (result != MAG_OK) {
        fprintf(stderr, "%s\n", mag_strerror(result));
        return 1;
    }
    return 0;
}
```

Windowsでワイド文字のファイル名を扱う場合は `wmain(int argc, wchar_t **argv)` と `mag_load_w()`、`mag_save_w()` を使用します。同梱の `samples/mag2mag.c` を参照してください。

### 7.2 メモリへのMAG出力

```c
#include <stdlib.h>
#include "mag.h"

int encode_mag(const MAGIMAGE *image, void **data, size_t *size)
{
    void *buffer;
    int result;

    *data = NULL;
    *size = 0;
    result = mag_save_memory(image, NULL, 0, size);
    if (result != MAG_OK) {
        return result;
    }
    buffer = malloc(*size);
    if (!buffer) {
        *size = 0;
        return MAG_ERR_MEMORY;
    }
    result = mag_save_memory(image, buffer, *size, size);
    if (result != MAG_OK) {
        free(buffer);
        *size = 0;
        return result;
    }
    *data = buffer;
    return MAG_OK;
}
```

呼び出し側は有効な `data`、`size` を渡し、成功時のバッファを `free()` します。

### 7.3 表示画素の読み書き

画像の左上を (0, 0) とした表示範囲内の座標を指定し、色番号を書き換える例です。

```c
#include "mag.h"

int set_index(MAGIMAGE *image, uint32_t x, uint32_t y, unsigned int index)
{
    uint8_t *row;
    size_t px;

    if (!image || x >= mag_get_width(image) || y >= mag_get_height(image) ||
        index >= mag_get_colors(image)) {
        return MAG_ERR_ARGUMENT;
    }
    row = mag_get_pixels(image) + (size_t)y * mag_get_stride(image);
    px = (size_t)x + mag_get_pixel_offset(image);
    if (mag_get_bpp(image) == 8) {
        row[px] = (uint8_t)index;
    } else if (px & 1u) {
        row[px / 2] = (uint8_t)((row[px / 2] & 0xf0u) | index);
    } else {
        row[px / 2] = (uint8_t)((row[px / 2] & 0x0fu) | (index << 4));
    }
    return MAG_OK;
}
```

### 7.4 パレットと文字列の編集

```c
#include "mag.h"

int create_example(MAGIMAGE **out_image)
{
    MAGIMAGE *image = NULL;
    MAGCOLOR *palette;
    int result;

    if (!out_image) {
        return MAG_ERR_ARGUMENT;
    }
    *out_image = NULL;
    result = mag_create(320, 200, 4, &image);
    if (result != MAG_OK) {
        return result;
    }
    result = mag_set_screen_mode(image, MAG_MODE_200LINES);
    if (result == MAG_OK) {
        result = mag_set_machine_name(image, "PC98");
    }
    if (result == MAG_OK) {
        result = mag_set_comment(image, "Sample image");
    }
    if (result != MAG_OK) {
        mag_free_image(image);
        return result;
    }
    palette = mag_get_palette(image);
    palette[0].r = 32;
    palette[0].g = 64;
    palette[0].b = 128;
    *out_image = image;
    return MAG_OK;
}
```

すべての画素は初期値の色番号0のままなので、画像全体がパレットの0番に設定した色になります。縦長画素を補正するビューアでは320×400相当で表示されます。

### 7.5 破損修復読み込み

```c
#include <stdio.h>
#include "mag.h"

int recover_to_mag(const char *input, const char *output)
{
    MAGIMAGE *image = NULL;
    int result;
    int load_result;

    result = mag_load_ex(input, MAG_LOAD_RECOVER, &image);
    if (result < 0) {
        return result;
    }
    if (result == MAG_WARN_PARTIAL) {
        fprintf(stderr, "Warning: %s\n", mag_strerror(result));
    }
    load_result = result;
    result = mag_save(output, image);
    mag_free_image(image);
    if (result != MAG_OK) {
        return result;
    }
    return load_result;
}
```

この例では、保存に成功した場合も読み込み時の戻り値を返します。呼び出し側で `MAG_WARN_PARTIAL` を確認すれば、破損があった画像を保存したことが分かります。なお、修復後の画像は元の画像を完全に復元したものとは限らず、破損ファイルに残っていた情報が失われている可能性もあるため、安易に元ファイルを上書きしないことを推奨します。

### 7.6 DIBへ変換しBMPとして保存

```c
#include <stdio.h>
#include <stdlib.h>
#include "mag.h"

static void put_le32(unsigned char *p, uint32_t n)
{
    p[0] = (unsigned char)n;
    p[1] = (unsigned char)(n >> 8);
    p[2] = (unsigned char)(n >> 16);
    p[3] = (unsigned char)(n >> 24);
}

int save_bmp(const MAGIMAGE *image, const char *filename)
{
    unsigned char header[14] = { 'B', 'M' };
    void *dib;
    size_t size;
    FILE *file;
    int result;

    result = mag_to_dib(image, NULL, 0, &size);
    if (result != MAG_OK) {
        return result;
    }
    dib = malloc(size);
    if (!dib) {
        return MAG_ERR_MEMORY;
    }
    result = mag_to_dib(image, dib, size, &size);
    if (result != MAG_OK) {
        free(dib);
        return result;
    }
    put_le32(header + 2, (uint32_t)(14 + size));
    put_le32(header + 10, 14u + 40u + mag_get_colors(image) * 4u);
    file = fopen(filename, "wb");
    if (!file) {
        free(dib);
        return MAG_ERR_OPEN;
    }
    if (fwrite(header, 1, sizeof(header), file) != sizeof(header) ||
        fwrite(dib, 1, size, file) != size) {
        result = MAG_ERR_WRITE;
    }
    if (fclose(file) != 0) {
        result = MAG_ERR_WRITE;
    }
    free(dib);
    return result;
}
```

Windowsでワイド文字のファイル名を指定する場合は `fopen()` の代わりに `_wfopen(filename, L"wb")` を使用します（`filename` は `const wchar_t *` 型）。

## 8. 関連文書・サンプル

| ファイル | 内容 |
|---|---|
| `mag.h` | 公開APIの正式な宣言 |
| `README.md` | ビルドと基本的な利用方法 |
| `samples/mag2bmp.c` | MAG/MKIからBMPへ変換、破損修復オプション |
| `samples/mag2mag.c` | MAGへの保存・MAKIからの変換 |
| `samples/maginfo.c` | 画像情報の表示 |
| `samples/magview.c` | Windows GDIによる等倍表示、縦長画素の補正、破損修復読み込み |
| `samples/sample_path.c` | Windows・その他のOSのファイル入出力の共通化 |

