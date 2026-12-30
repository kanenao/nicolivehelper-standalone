# KANACHIN NicoLive Multi Viewer v0.1.2
## 使い方（Windows 64bit / OBS Studio 33.0.3）
1. GitHub Actions の成功した Windows-x64 artifact をダウンロード・解凍。
2. OBS Studioを終了し、Setup-x64.exeをダブルクリックして上書きインストール。
3. OBSを起動 → ドック → KANACHIN NicoLive Multi Viewer v0.1.2。
4. 「v0.1.2｜操作準備完了」と表示されることを確認。番組1〜4のタブでURLまたはlv番号を入力し、「開始・表示」を押す。4件まとめて開始する場合は「入力済みを開始して表示」。
5. 初期状態はミュート。音声を聞くにはミュートを解除。必要な場合はコメント表示をON。
6. スタジオモードではプレビューへ切替。配信への反映はOBSのトランジションを手動で操作。通常モードで「開始・表示」を押すと現在のシーンを切り替えるので、配信中は注意。

ドックが見当たらない場合は「ツール → KANACHIN NicoLive - Open controls」でも再表示可能。旧ドックの保存状態を持ち越さないよう識別子を変更しています。
再び空白になる場合は OBS のヘルプ → ログファイル → 現在のログを表示で [KNV] を検索し、画面とログを報告してください。URLや認証情報は公開しないでください。
CMake / Visual Studio は利用者側には不要です。セットアップは未署名の開発版です。通常インストール版のOBS 33.0.3をビルド基準とし、他のバージョン・実機起動・実配信は未検証。許諾のある公開配信のみ再配信してください。
## 開発者
OBS 33.0.3 の公式コミットをチェックアウトしてSHA照合、公式CMakePresetsの依存パッケージSHA256でQt等を検証。Windows CIでコンパイル、CTest、PE検査、インストーラ生成。Git、Visual Studio 2022、CMake 3.28以上、Inno Setup 6のある開発PCでは build-windows.ps1 を実行可能。
