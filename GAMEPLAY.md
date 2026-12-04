# GM31 No.8 オープンフィールド

Visual Studio でソリューションを開き、**Debug / x64** を選んでビルド・実行します。プレイヤーは Mixamo の **Knight D Pelegrini** です。歩行・ジャンプ・横斬り・縦斬りには、No.7 で保存した `.gmotion` を使います。

| キー | 操作 |
| --- | --- |
| W / A / S / D | カメラを基準に前後左右へ移動 |
| Space | ジャンプ |
| J / K | 剣の横振り / 縦振り |
| R | No.7 のモーション設定を再読み込み |

移動中やジャンプ中にも剣を振れます。キー操作が効かないときは、フィールドをクリックしてゲームにフォーカスを戻してください。

## プレイヤーモデルの差し替え

- `assets/model/player/player.glb` がゲーム用の騎士モデルです。元の騎士 FBX は `assets/model/player/mixamo/`、ダウンロードしたモーション FBX は `assets/motion/mixamo/` にあります。
- `player.cfg` の `motion_source gmotion` で、No.7 の関節の動きを Mixamo のボーンに適用します。同じ形式の別の Mixamo モデルを使う場合は、T-Pose を GLB に書き出して置き換え、`torso`・`head`・`hand` のボーン名をモデルに合わせます。
- クリップを内蔵した GLB を使う場合は、`player.cfg.example` をもとに `motion_source embedded` と各クリップ名を設定できます。歩行とジャンプはその場で再生する動きを使います。ジャンプの移動量はゲーム側の重力と初速で決まります。
- ゲーム内の **Reload player model** でモデルと設定を読み直せます。**Show sword / torso / head hitboxes** をオンにすると、剣・胴体・頭の判定を半透明の立体で確認できます。`yaw`、各 `*_offset`、`sword_rotation` で位置や向きを調整し、`torso_radius` と `head_radius` で球の大きさを調整できます。

## 提出動画で確認する動き

1. 差し替えたモデルで地形を歩き、ジャンプと剣振りを行います。当たり判定を表示すると、剣のカプセルと胴体・頭の球が動きに追従します。
2. 初期位置の正面にある青い箱と、右手にある橙色の円柱に向かって歩きます。側面に当たると移動が止まり、接触した障害物の色と画面の `Contact` が変わります。正面奥には高い壁があり、同様に確認できます。
3. 箱に当たった状態から W を押しながら Space を押すと、上に乗れます。いったん W を離して `Surface: Box` を確認し、もう一度 W で縁から降りると `Air` を経て `Terrain` に戻ります。
4. **Reset position** で初期位置に戻り、右の円柱で D と Space を使って同じ手順を繰り返します。円柱の上では `Surface: Cylinder` と表示されます。

起動引数 `--editor` で No.7 の編集画面を開けます。編集方法は [MOTION_EDITOR.md](MOTION_EDITOR.md) を参照してください。R は `assets/motion/keyframes/` 内の4つの `.gmotion` を読み直し、騎士のポーズにも反映します。
