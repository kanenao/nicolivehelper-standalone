# KANACHIN NicoLive Multi Viewer v0.1.1
**Windows x64 / OBS Studio ネイティブプラグイン — ソース開発版**

現在のZIPはソース一式です。ビルド済みDLLは含みません。OBS 31.1.1を基準に、Visual Studio 2022・CMakeでビルドする設計です。実機での動作確認はまだ行っていません。

## 搭載したコード

- OBSのドック「KANACHIN NicoLive Multi Viewer」。
- 公開ニコ生の4番組を独立セッションで接続。番組IDまたは公式視聴URLを受け付けます。
- 2×2の専用シーンを新規作成し、映像とコメントを個別ソースとして配置します。既存シーンの配置を変更しません。
- 直接モード：既存KANACHIN LIVE INFOのNicoLiveClientを4インスタンス使用。視聴WebSocket、ping/pong、keepSeat、HLS URL検証、NDGRコメントを利用し、OBS標準FFmpegメディアソースで映像・音声を再生します。
- 各枠で音量・ミュートを調整できます（初期ミュート）。
- 各枠のコメント表示を明示ONにすると、受信本文を白字・黒縁で右から左へ流す専用の透明OBSソース。4レーン、50文字上限、7秒で消えます。混雑時は間引きます（初期OFF、投稿・録音・保存なし）。
- 視聴セッションの再接続と、映像状態エラー時の再接続。放送終了・HTTP 401/403/429では停止します。完全なネットワーク障害検知・24時間耐久性は未確認です。
- 予備の公式ページモード：OBS Browser Sourceで視聴ページを表示します。OBSの「対話」で再生やコメントを操作してください。ページ側のログインやレイアウトに依存し、映像領域のみの自動切り抜きやエラー自動検知は未対応です。
- Streamlinkや外部ブラウザを必須にしていません。

## Windowsでビルド

1. Visual Studio 2022 Community等をインストールし、「C++によるデスクトップ開発」とWindows SDKを選択。
2. CMake 3.28以上をPATHに追加する。GitHubへの接続が必要です。
3. ZIPを展開し、このフォルダでPowerShellを開く。
4. 下記を実行（初回は依存ライブラリをダウンロードしOBS SDKをビルドするため時間がかかります）。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build-windows.ps1
```

実行ポリシー指定はこのプロセスに限ります。スクリプトを確認してから実行してください。管理者権限はビルドには不要です。

ビルド・CTestが成功した場合のみ `dist/KANACHIN-NicoLive-Multi-Viewer-v0.1.1-win64.zip` が作られます。
依存は既存OBS版のbuildspecを基にOBS 31.1.1 / obs-deps 2025-07-11へ固定。Windows SDK・Qtの組み合わせは実機で検証してください。
手動SDK利用時は `-DKNV_AUTO_DEPS=OFF -DCMAKE_PREFIX_PATH="...` を指定して構成できます（Qt6とOBS開発用CMakeパッケージのパスが必要）。

### GitHub Actionsでビルドする場合
このフォルダの中身を別のGitHubリポジトリのルートに置き、Actions > Windows x64 build > Run workflow を実行。成功後にArtifactsからWindows用ZIPを取得できます。ワークフローは用意済みですが今回未実行です。

## OBS（テスト環境）へのインストール

1. OBS 31.1.1 Windows x64のテスト用インストールを用意。既存のシーンコレクションをバックアップ。
2. OBSを終了してから、ビルド済みZIPの `obs-plugins` と `data` をOBSインストール先（通常 `C:\Program Files\obs-studio`）にコピー。既存ファイル全体を上書きしないでください。
3. OBSを起動。ドックメニューから **KANACHIN NicoLive Multi Viewer** を開く。
4. 1〜4枠へ実際の公開放送中のlv番号を入力。
5. 「入力済みを開始」→「4画面シーンを表示」。
6. 必要な枠だけミュート解除、コメントは公開表示可能な場合だけON。
7. 停止は各枠の「停止」または「全停止」。

OBSの配信開始・公開は自動操作しません。スタジオモードではプレビュー側に切り替わる場合があります。各枠のメディアソースはOBSのミキサーやシーン配置からも操作できます。
この版では再起動時のID・設定の復元は未実装です。新規シーンが同名の場合は番号を付加するため、不要な空シーンは手動で整理してください。

## 重要な制約
- 公開視聴・再配信権限は別です。再配信は権利者から許可を得た素材に限ります。
- ログイン必須、有料、限定、DRM、IP/同時視聴制限は対象外。アクセス制限を回避しません。
- 署名付きHLS URLはOBS Media Sourceの入力設定に一時保持されます。停止・終了時に空文字で消去しますが、OBSによる自動保存・ログ・異常終了時の保持の可能性があるため、接続中のシーンコレクションやログを外部共有しないでください。
- コメントには不適切な投稿が含まれ得ます。公開表示は初期OFF。モデレーションは未実装。
- 既存のKANACHIN TVのWeb状態API、RTMP/HLS出力、ニュース、アンケートの設定は変更していません。既存OBSプラグインとは別モジュールです。
- OBS接続、4番組のリアルタイム映像、音声、NDGRコメント、描画透明度、再接続、CPU/GPU負荷はWindows実機未確認。

## テスト
```sh
g++ -std=c++17 -Wall -Wextra -pedantic -Isrc tests/core_tests.cpp -o knv-core-tests
./knv-core-tests
```
またはCMakeがあれば `cmake --preset core-tests` → `cmake --build --preset core-tests` → `ctest --test-dir build_core --output-on-failure`。

詳細は docs/TEST-REPORT.md および docs/KANACHIN-TV-INTEGRATION.md。
