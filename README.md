# PortfolioGame

C++ と DirectX 11 で開発中のゲームです。授業で配布されたフレームワークのひな型をもとに、3D モデルの描画やライティングを追加しています。

現在は、固定カメラから塔と床を表示し、ライトを調整できる段階です。プレイヤー操作、カメラ操作、当たり判定、サウンドはまだ実装していません。

## 使用技術

- C++17
- DirectX 11 / HLSL
- [Assimp](https://github.com/assimp/assimp) 6.0.2(モデル読み込み)
- [DirectXTK](https://github.com/microsoft/DirectXTK)(数学ライブラリ、テクスチャ読み込み)
- [Dear ImGui](https://github.com/ocornut/imgui) 1.91.0 WIP(デバッグ UI)

## ひな型に追加した主な機能

- **シーン管理:** `Scene` と `GameObject` によるオブジェクトの追加、更新、描画
- **モデル描画:** Assimp で FBX を読み込み、メッシュごとに描画
- **ライティング:** 環境光、平行光、カメラに追従するフラッシュライト
- **デバッグ描画:** 球、円錐、カプセルのワイヤーフレーム表示
- **デバッグ UI:** ImGui によるライトとカメラの調整
- **リサイズ対応:** F11 の疑似フルスクリーンと、比率を保った表示

## 操作方法

| 操作 | 内容 |
|---|---|
| F11 | フルスクリーンの切り替え |
| ESC | 終了の確認 |
| マウス | ImGui の操作 |

## ビルド方法

### 必要なもの

- Visual Studio(C++ によるデスクトップ開発、ツールセット v143)
- Windows SDK
- DirectXTK と Assimp 6.0.2(このリポジトリには含まれていません)

### ライブラリの配置

プロジェクトは次の場所を参照します。

```text
C:\directxtk\include
C:\directxtk\lib\x64\Debug
C:\directxtk\lib\x64\Release
C:\assimp\6.0.2\include
C:\assimp\6.0.2\lib
C:\assimp\6.0.2\bin
```

### 実行

1. `DX22_01_plane.sln` を Visual Studio で開きます。
2. 構成を `Debug` または `Release`、プラットフォームを `x64` にします。
3. F5 で実行します。

シェーダーと素材は相対パスで読み込むため、作業ディレクトリは `DX22_01_plane` プロジェクトのフォルダにしてください。

## クレジット

- フレームワークのひな型、塔のモデル、床のテクスチャ: 学校の授業で配布された教材
- Dear ImGui: Omar Cornut 氏ほか(MIT ライセンス、[imgui/LICENSE.txt](imgui/LICENSE.txt))
- DirectXTK: Microsoft(MIT ライセンス)
- Assimp: Assimp チーム(BSD ライセンス)

## ライセンス

授業の教材を含むため、このリポジトリ全体には再利用を許可するライセンスを設定していません。Dear ImGui は上記のライセンスに従います。
