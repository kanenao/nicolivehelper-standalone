# KANACHIN TV 既存開発との照合

- [kanachin-app-collection main README](https://github.com/kanenao/kanachin-app-collection/blob/main/README.md)：公開API、ランキングのデータ取得、配信状態と未取得の区別を確認。
- [kanachin-app-collection PR #224](https://github.com/kanenao/kanachin-app-collection/pull/224)：docs/independent-tv.md の差分を確認。既存のOBS→MediaMTX RTMP→HLS配信と、認証付き /api/independent-tv の状態送信設計を確認。mainの同パスは今回404。ランキング側の本番設定には触れていない。
- [kanachin-app-collection PR #244](https://github.com/kanenao/kanachin-app-collection/pull/244)：ランキング・イベント変更ファイル一覧を確認。今回の動画取得機能とは分離。
- [nicolivehelper-standalone PR #4](https://github.com/kanenao/nicolivehelper-standalone/pull/4)：既存 KANACHIN LIVE INFO for OBS のREADME、NicoLiveClient、NicoWatchSocket、NicoProtocol、buildspec、Windows依存ビルド設定、プロトコルテストを確認。

既存の src/nico-live-client.* / nico-watch-socket.* / nico-protocol.* と tests/nico-protocol-test.cpp、依存ビルド設定はユーザーの関連PRの追加差分から再利用。新規プラグインの独自IDを付け、4インスタンスの接続、4枠配置、個別音声、流れるコメント、アクセス制限時の停止を追加。既存PR・mainへのコミットやデプロイはしていません。

初期版には状態APIの送信を含めません。後続版で既存のRTMP出力プロファイルをそのまま使い、共通のOBS制御と接続する方針です。

関連資料:
- https://docs.obsproject.com/reference-frontend-api
- https://docs.obsproject.com/reference-scenes
