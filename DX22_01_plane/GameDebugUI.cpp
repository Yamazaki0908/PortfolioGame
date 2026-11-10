#include "GameDebugUI.h"

#include "Collision.h"
#include "Enemy.h"
#include "Player.h"
#include "WaypointGraph.h"
#include "imgui.h"

void GameDebugUI::DrawEnemy(Enemy& enemy, const WaypointGraph& waypoints)
{
	ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Enemy"))
	{
		const auto& position = enemy.GetTransform().position;
		ImGui::Text("Order: %s  Move: %s",
			Enemy::GetOrderName(enemy.GetOrder()),
			Enemy::GetMoveStatusName(enemy.GetMoveStatus()));
		ImGui::Text("Position: %.2f, %.2f, %.2f", position.x, position.y, position.z);
		ImGui::Text("Speed: %.2f", enemy.GetHorizontalSpeed());
		ImGui::Text("Path: point %d / %d, %.2f left",
			static_cast<int>(enemy.GetPathIndex()),
			static_cast<int>(enemy.GetPath().size()),
			enemy.GetRemainingPathLength());
		ImGui::Text("Paths searched: %d  Last A* expanded: %d nodes",
			enemy.GetRepathCount(), waypoints.GetLastExpandedCount());
		ImGui::Text("Waypoints: %d nodes, %d links",
			static_cast<int>(waypoints.GetNodes().size()), waypoints.GetLinkCount());

		// Temporary orders until the perception FSM drives the enemy.
		if (ImGui::Button("Patrol")) { enemy.SetOrder(Enemy::Order::Patrol); }
		ImGui::SameLine();
		if (ImGui::Button("Walk to player")) { enemy.SetOrder(Enemy::Order::WalkToPlayer); }
		ImGui::SameLine();
		if (ImGui::Button("Follow player")) { enemy.SetOrder(Enemy::Order::FollowPlayer); }
		if (ImGui::Button("Stop")) { enemy.SetOrder(Enemy::Order::Stop); }
		ImGui::SameLine();
		if (ImGui::Button("Respawn##Enemy")) { enemy.Respawn(); }

		if (ImGui::CollapsingHeader("Movement##Enemy"))
		{
			Enemy::Settings& settings = enemy.GetSettings();
			ImGui::SliderFloat("Walk speed##Enemy", &settings.walkSpeed, 0.5f, 8.0f);
			ImGui::SliderFloat("Chase speed##Enemy", &settings.chaseSpeed, 0.5f, 10.0f);
			ImGui::SliderFloat("Acceleration##Enemy", &settings.acceleration, 1.0f, 40.0f);
			ImGui::SliderFloat("Turn speed##Enemy", &settings.turnSpeed, 1.0f, 30.0f);
			ImGui::SliderFloat("Repath interval", &settings.repathInterval, 0.1f, 3.0f);
			ImGui::SliderFloat("Patrol wait", &settings.patrolWait, 0.0f, 5.0f);
		}

		if (ImGui::CollapsingHeader("View##Enemy", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox("Show waypoints", &m_EnemyView.showWaypoints);
			ImGui::Checkbox("Show path", &m_EnemyView.showPath);
		}
	}
	ImGui::End();
}

void GameDebugUI::DrawPlayer(Player& player, const RaycastHit* forwardHit)
{
	ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Player"))
	{
		ImGui::TextUnformatted("WASD / Arrows: move  Shift: run  C: crouch");

		const auto& position = player.GetTransform().position;
		ImGui::Text("State: %s", Player::GetMoveStateName(player.GetMoveState()));
		ImGui::Text("Position: %.2f, %.2f, %.2f", position.x, position.y, position.z);
		ImGui::Text("Speed: %.2f  Height: %.2f",
			player.GetHorizontalSpeed(), player.GetCurrentHeight());
		ImGui::Text("Grounded: %s  Stand blocked: %s",
			player.IsGrounded() ? "yes" : "no",
			player.IsStandBlocked() ? "yes" : "no");
		if (forwardHit != nullptr)
		{
			ImGui::Text("Forward ray: hit box %d at %.2f",
				forwardHit->boxIndex, forwardHit->distance);
		}
		else
		{
			ImGui::TextUnformatted("Forward ray: no hit");
		}

		if (ImGui::Button("Respawn"))
		{
			player.Respawn();
		}

		if (ImGui::CollapsingHeader("Movement"))
		{
			Player::Settings& settings = player.GetSettings();
			ImGui::SliderFloat("Walk speed", &settings.walkSpeed, 0.5f, 10.0f);
			ImGui::SliderFloat("Run speed", &settings.runSpeed, 0.5f, 15.0f);
			ImGui::SliderFloat("Crouch speed", &settings.crouchSpeed, 0.2f, 5.0f);
			ImGui::SliderFloat("Acceleration", &settings.acceleration, 1.0f, 40.0f);
			ImGui::SliderFloat("Gravity", &settings.gravity, 1.0f, 60.0f);
			ImGui::SliderFloat("Radius", &settings.radius, 0.1f, 1.0f);
			ImGui::SliderFloat("Stand height", &settings.standHeight,
				settings.crouchHeight + 0.1f, 3.0f);
			ImGui::SliderFloat("Crouch height", &settings.crouchHeight,
				settings.radius * 2.0f, settings.standHeight - 0.1f);
		}

		if (ImGui::CollapsingHeader("View", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox("Camera follows player", &m_PlayerView.followCamera);
			ImGui::SliderFloat("Camera distance", &m_PlayerView.cameraDistance, 2.0f, 30.0f);
			ImGui::SliderFloat("Camera height", &m_PlayerView.cameraHeight, 0.5f, 20.0f);
			ImGui::Checkbox("Show colliders", &m_PlayerView.showColliders);
			ImGui::Checkbox("Show forward ray", &m_PlayerView.showForwardRay);
		}
	}
	ImGui::End();
}

void GameDebugUI::Draw()
{
	ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_FirstUseEver);
	ImGui::Begin("Debug Draw");
	ImGui::Checkbox("Enabled", &m_DebugDraw.enabled);

	ImGui::Text("Sphere");
	ImGui::DragFloat3("Position##Sphere", &m_DebugDraw.spherePosition.x, 0.1f);
	ImGui::DragFloat("Radius##Sphere", &m_DebugDraw.sphereRadius, 0.1f, 0.01f, 20.0f);

	ImGui::Text("Cone");
	ImGui::DragFloat3("Apex##Cone", &m_DebugDraw.coneApex.x, 0.1f);
	ImGui::DragFloat3("Direction##Cone", &m_DebugDraw.coneDirection.x, 0.1f);
	ImGui::DragFloat("Height##Cone", &m_DebugDraw.coneHeight, 0.1f, 0.01f, 30.0f);
	ImGui::DragFloat("Radius##Cone", &m_DebugDraw.coneRadius, 0.1f, 0.01f, 20.0f);

	ImGui::Text("Capsule");
	ImGui::DragFloat3("Start##Capsule", &m_DebugDraw.capsuleStart.x, 0.1f);
	ImGui::DragFloat3("End##Capsule", &m_DebugDraw.capsuleEnd.x, 0.1f);
	ImGui::DragFloat("Radius##Capsule", &m_DebugDraw.capsuleRadius, 0.1f, 0.01f, 20.0f);
	ImGui::End();

	if (ImGui::Begin("Lighting"))
	{
		ImGui::DragFloat3("Direction", m_Lighting.direction, 0.005f);
		ImGui::ColorEdit3("Light color", m_Lighting.color);
		ImGui::SliderFloat("Ambient", &m_Lighting.ambient, 0.0f, 0.5f);
		ImGui::Separator();
		ImGui::DragFloat3("Flash position", m_Lighting.flashPosition, 0.1f);
		ImGui::DragFloat3("Flash direction", m_Lighting.flashDirection, 0.01f);
		ImGui::SliderFloat("Flash range", &m_Lighting.flashRange, 1.0f, 100.0f);
		ImGui::SliderFloat(
			"Flash inner angle",
			&m_Lighting.flashInnerAngleDeg,
			1.0f,
			m_Lighting.flashOuterAngleDeg - 1.0f);

		ImGui::SliderFloat(
			"Flash outer angle",
			&m_Lighting.flashOuterAngleDeg,
			m_Lighting.flashInnerAngleDeg + 1.0f,
			89.0f);

		ImGui::Checkbox(
			"Flash follows camera",
			&m_Lighting.flashFollowCamera);

		ImGui::Checkbox("Flash enabled", &m_Lighting.flashEnabled);
	}
	ImGui::End();

	if (ImGui::Begin("Camera Debug"))
	{
		ImGui::Checkbox("Edit camera pose", &m_CameraSettings.editPose);

		if (m_CameraSettings.editPose)
		{
			ImGui::DragFloat3("Position", m_CameraSettings.position, 0.1f);
			ImGui::DragFloat3("Target", m_CameraSettings.target, 0.1f);
		}
	}
	ImGui::End();
}
