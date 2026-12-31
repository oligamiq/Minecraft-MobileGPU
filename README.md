# Minecraft-MobileGPU

Androidスマホ上でMinecraft Java版を動かし、PCを画面・キーボード・マウスとして使う試作です。
PCとスマホは **Wi-Fi Direct** (スマホを Group Owner とした直接 Wi-Fi + TCP 通信) でつなぎます。USB ドライバ入れ替え (WinUSB / Zadig) や ADB、scrcpy は不要です。

> **開発中です。** 実機での Wi-Fi Direct グループ起動および TCP ハンドシェイクは確認済みですが、実アカウントでのサインイン・ゲームの起動と操作・FPS・遅延は未確認です。

## 状況

| 項目 | 状態 |
|---|---|
| 通信プロトコル (C++ / Java) | 端末なしの結合テストで確認 |
| PCのブラウザでのMicrosoftサインイン | 実装済み。偽のアカウント処理で確認 |
| 映像のエンコード・デコード、入力の受け渡し | 実装済み。合成データで確認 |
| Android APK (arm64, デバッグ署名) | ビルド成功。インストールは未実施 |
| Windows用viewer | クロスビルド成功。Windowsでの実行は未確認 |
| 実機での動作、FPS、遅延 | 未確認 |

## 構成

| ディレクトリ | 内容 |
|---|---|
| `protocol/` | MCPG v1のレコード形式 |
| `pc/` | TCP 接続・OS Wi-Fi 自動接続 (Windows `netsh` / Linux `nmcli`) |
| `viewer/` | PCのアプリ (SDL3 + FFmpeg) |
| `android/` | Android側のコード (Wi-Fi Direct Group Owner / TCP) と、Amethystに当てるpatch |
| `video/` | Androidの映像エンコード |
| `integration/` | C++とJavaをつなぐ結合テスト |
| `windows/` | Windows向けビルド |
| `auth/` | ログ出力の削除patchとビルド用スクリプト。デバイスコード方式のコードは不使用 |

仕様は [docs/superpowers/specs/2026-12-31-wifi-direct-remote-java.md](docs/superpowers/specs/2026-12-31-wifi-direct-remote-java.md) が現行です。
`docs/superpowers/specs/2026-12-31-aoa-remote-java.md` と `docs/design.md`・`scripts/` は、以前の方式 (AOA / MobileGL / scrcpy) のもので、今は使いません。

## リリースから始める

ソースからビルドせずに試す場合は、[GitHub Releases](https://github.com/oligamiq/Minecraft-MobileGPU/releases) から最新のプレリリースをダウンロードしてください。

1. **Android**: `minecraft-mobilegpu-android-arm64-debug.apk` をスマホにインストールします (arm64-v8a / デバッグ署名)。
2. **PC (Windows)**: `minecraft-mobilegpu-windows-x64.zip` を任意のフォルダに展開します (`mobilegpu-viewer.exe`, `mobilegpu-pc.exe` と必要な DLL が一式入っています。ドライバ入れ替えは不要です)。
3. **PC (Linux)**: `minecraft-mobilegpu-linux-x64.tar.gz` を展開します (システムに SDL3, FFmpeg 8 の共有ライブラリ、自動 Wi-Fi 接続を使う場合は `nmcli` が必要です。合わない場合は下の「ビルド」を参照してください)。

展開後、下記の「使い方」の手順で Wi-Fi Direct 接続とサインインを行います。

## ビルド

### PC (Linux)

必要なもの: CMake, C++17コンパイラ, SDL3, FFmpegの開発ファイル。

```sh
cmake -S pc -B build-pc && cmake --build build-pc
cmake -S viewer -B build-viewer && cmake --build build-viewer --target mobilegpu-viewer
```

開発ファイルをシステムに入れず `deps/` に展開する場合は、[pc/README.md](pc/README.md) と
[viewer/README.md](viewer/README.md) を参照してください。

### PC (Windows)

[windows/README.md](windows/README.md) を参照してください。

### Android

[Amethyst-Android](https://github.com/AngelAuraMC/Amethyst-Android) の固定コミット
`b0c24f8b7646aeda6dba23bdbb1c71d778ef904f` を `Amethyst-Android/` に置き、patchとソースを適用します。
適用スクリプトは、未変更のcheckoutに一度だけ実行します。

```sh
git clone https://github.com/AngelAuraMC/Amethyst-Android.git
git -C Amethyst-Android checkout b0c24f8b7646aeda6dba23bdbb1c71d778ef904f
git -C Amethyst-Android submodule update --init --recursive
./auth/build-preflight/apply-overlay.sh
./auth/build-preflight/build-apk.sh
```

`build-apk.sh` は開発機の配置を前提にしています (`android-sdk/`, `tools/` のGradle 9.6.1とJDK 8,
JDK 21, NDK 27.3, 作業ディレクトリ `MCPG_ANDROID_BUILD_ROOT`)。準備の内容は
[auth/build-preflight/README.md](auth/build-preflight/README.md) にあります。

## 使い方

### サインイン

1. スマホ: Microsoftアカウントの追加を選び、**Start Wi-Fi Direct** を押します (権限ダイアログが出たら許可してもう一度押します)。
2. スマホ画面に **SSID** (`DIRECT-...`) と **Password**、接続先 (`192.168.49.1:40613`) が表示されます。
3. PC:
   - **Windows で通常の Wi-Fi (ネット接続) を維持したまま繋ぐ場合 (WinRT Wi-Fi Direct + ルート自動修正)**:
     ```powershell
     .\mobilegpu-viewer.exe --login --wifi-p2p
     ```
     (初回はルートテーブル修正のため管理者権限の確認が出ます。同じ Wi-Fi LAN や USB テザリングを使う場合は `--host <スマホのIP>` でも接続できます。)
   - **SSID / パスワードを指定して繋ぐ場合**:
     ```sh
     # Linux
     ./mobilegpu-viewer --login --wifi-ssid "DIRECT-..." --wifi-pass "パスワード"
     # Windows (PowerShell)
     .\mobilegpu-viewer.exe --login --wifi-ssid "DIRECT-..." --wifi-pass "パスワード"
     ```
     (`--login` 時は、まず現在のネットで `O` → 認証 → `V` を押したタイミングで Wi-Fi Direct に切り替わります。手動で接続済みの場合は `--login` のみで接続できます。)
4. PC: `O` を押してブラウザでサインインする
5. PC: 最後に表示される白紙ページのURL全体をコピーし、viewerで `V` を押す

URLには一時的な認可コードが入っているので、他の人に見せないでください。
コードの引き換えと所有確認はスマホで行い、トークンはPCに送りません。

### ゲーム

1. スマホでゲームを起動し、**Remote PC** を選ぶ
2. スマホの画面で **Start / stop Wi-Fi Direct** を押す (表示される SSID / Password に接続)
3. PC:
   ```sh
   # Linux
   ./mobilegpu-viewer --connect --wifi-ssid "DIRECT-..." --wifi-pass "パスワード"
   # Windows (PowerShell)
   .\mobilegpu-viewer.exe --connect --wifi-ssid "DIRECT-..." --wifi-pass "パスワード"
   ```
   (接続済みなら `./mobilegpu-viewer --connect` / `.\mobilegpu-viewer.exe --connect` のみで接続できます。)

## テスト

リポジトリのルートで実行します。`deps/` の開発ファイルと、ffmpegコマンドを使います。

```sh
sh protocol/tests/run.sh
sh viewer/tests/run.sh
sh integration/run.sh
bash android/run-tests.sh   # Amethyst-Android/ がpatch適用前のときだけ通る
```

## 制限と注意

- サインインには公式MinecraftランチャーのクライアントID (`00000000402b5328`) を使います。将来使えなくなる可能性があります。
- APKにJava 8の実行環境は含まれません。
- APKはデバッグ署名です。正式版のAmethystには上書きできない可能性があります。データを残したい場合は、アンインストールしないでください。
- USBのアクセス権 (Linux) や、WinUSBドライバ (Windows) の設定が必要になることがあります。このプロジェクトは自動で変更しません。
- AmethystはLGPL-3.0です。このリポジトリ自体のライセンスは未設定です。
