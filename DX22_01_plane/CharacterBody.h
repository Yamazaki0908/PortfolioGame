#pragma once

#include <functional>
#include <vector>

#include "GameObject.h"
#include "IndexBuffer.h"
#include "SceneLighting.h"
#include "Shader.h"
#include "VertexBuffer.h"

// =============================================================================
// キャラクターの仮の体(見た目)
//
// プレイヤーと敵には、まだちゃんとしたモデル(スキンメッシュ)がない。
// そこで、カプセル形の体に、向いている方向がわかる目印を付けた形で描く。
//   - プレイヤー: 顔の前に明るい帯(どちらを向いているか分かるように)
//   - 敵: 2 つの赤い目。1 より大きい色にしているので、暗闇でもぼんやり光って見える
//
// 体の位置・向き・高さ(しゃがむと低くなる)は、毎フレーム PoseProvider から受け取る。
// こうすると Player や Enemy のコードを変えずに、どのキャラクターにも使える。
// =============================================================================
class CharacterBody : public GameObject
{
public:
	// 体の今の姿勢
	struct Pose
	{
		DirectX::SimpleMath::Vector3 feet{ 0.0f, 0.0f, 0.0f }; // 足元の位置
		float yaw = 0.0f;     // 向き(0 で +z を向く)
		float height = 1.8f;  // 身長
		float radius = 0.35f; // 体の半径
		float tilt = 0.0f;    // 倒れている角度(ラジアン。+π/2 であおむけ、-π/2 でうつぶせ)。撃たれた敵に使う
		bool visible = true;  // false なら描かない(カメラが体のすぐ近くまで寄ったときなど)
	};
	using PoseProvider = std::function<Pose()>;

	enum class FaceStyle
	{
		Visor, // 顔の前に横長の帯(プレイヤー)
		Eyes,  // 2 つの目(敵)
	};

	CharacterBody(PoseProvider provider, SceneLighting* lighting,
		const DirectX::SimpleMath::Color& bodyColor,
		const DirectX::SimpleMath::Color& faceColor,
		FaceStyle face);

	void Init() override;
	void Draw(Camera* camera) override;

private:
	// 縦長のカプセルの頂点を作る(半径 kMeshRadius、高さ 1。足元が y = 0)
	void BuildCapsule(const DirectX::SimpleMath::Color& color);
	// 顔の目印(小さな箱)を足す
	void AddFaceBox(const DirectX::SimpleMath::Vector3& min, const DirectX::SimpleMath::Vector3& max,
		const DirectX::SimpleMath::Color& color);
	// 三角形を 1 つ足す。outward(外向き)と逆向きなら頂点の順番を入れ替える
	void AddTriangle(unsigned int a, unsigned int b, unsigned int c,
		const DirectX::SimpleMath::Vector3& outward);

	PoseProvider m_Provider;
	SceneLighting* m_Lighting = nullptr;
	DirectX::SimpleMath::Color m_BodyColor;
	DirectX::SimpleMath::Color m_FaceColor;
	FaceStyle m_Face = FaceStyle::Visor;

	std::vector<VERTEX_3D> m_Vertices;
	std::vector<unsigned int> m_Indices;
	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	IndexBuffer m_IndexBuffer;
	Shader m_Shader;
	bool m_Ready = false;
};
