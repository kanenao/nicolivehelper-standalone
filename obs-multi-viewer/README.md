# KANACHIN NicoLive Multi Viewer v0.1.1
## 使い方（Windows 64bit）
1. GitHub Actions の成功したビルドから Windows-x64 artifact をダウンロード・解凍してください。
2. OBS Studioを終了し、Setup-x64.exeをダブルクリック。
3. OBS Studioの位置とバージョンを確認してインストール。Windowsの管理者承認が必要です。
4. OBSを起動 → ドック → KANACHIN NicoLive Multi Viewer。
5. ニコ生URLを最大4番組入力 → 入力済みを開始 → 4画面シーンを表示。

CMake / Visual Studio は利用者側には不要です。セットアップは未署名の開発版です。
アンインストールはOBSを閉じ、Windows設定の「インストールされているアプリ」から実行してください。
通常インストール版のOBS 31.1.1を開発基準にしています。ポータブル版・他のOBSバージョンは未検証。
許諾のある公開配信のみ再配信してください。ログイン必須・視聴制限回避には対応しません。

## 開発者
Windows 2022 GitHub Actionsで固定OBS SDK / Qt6をビルドし、CTest実行後、x64 PE DLLを検査してInno Setupでセットアップを生成します。成功時だけ成果物をアップロードします。Visual Studio 2022、CMake 3.28以上、Inno Setup 6が揃った開発PCでは build-windows.ps1 を実行可能です。
既存のv0.1.0ソースを継承。Windows実機ロード・4番組実再生は別途検証してください。
