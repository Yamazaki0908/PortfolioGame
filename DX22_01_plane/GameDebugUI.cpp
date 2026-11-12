#include "GameDebugUI.h"

#include "Collision.h"
#include "Enemy.h"
#include "Player.h"
#include "WaypointGraph.h"
#include "imgui.h"

#include <algorithm>
#include <cstdio>

// 敵のデバッグウィンドウ。
// 上から「今の状態」→「見えているもの(知覚)」→「状態遷移の履歴」→「調整用の数値」の順。
void GameDebugUI::DrawEnemy(Enemy& enemy, const WaypointGraph& waypoints)
{
	ImGui::SetNextWindowSize(ImVec2(380.0f, 0.0f), ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Enemy"))
	{
		// ---- 今の状態と警戒度 ----
		ImGui::Text("State: %s (%.1f s)  Move: %s",
			Enemy::GetStateName(enemy.GetState()),
			enemy.GetStateTime(),
			Enemy::GetMoveStatusName(enemy.GetMoveStatus()));

		const Enemy::Settings& settings = enemy.GetSettings();
		char suspicionText[32];
		std::snprintf(suspicionText, sizeof(suspicionText), "Suspicion %.2f", enemy.GetSuspicion());
		ImGui::ProgressBar(enemy.GetSuspicion(), ImVec2(-1.0f, 0.0f), suspicionText);
		ImGui::Text("Thresholds: alert %.2f  investigate %.2f  chase 1.00",
			settings.alertThreshold, settings.investigateThreshold);
		ImGui::Text("Time since seen: %.1f s  Caught: %d%s",
			(std::min)(enemy.GetTimeSinceSeen(), 999.0f),
			enemy.GetCatchCount(),
			enemy.IsTouchingPlayer() ? "  (touching)" : "");

		// ---- 知覚(今フレームの判定結果) ----
		if (ImGui::CollapsingHeader("Perception", ImGuiTreeNodeFlags_DefaultOpen))
		{
			const EnemyPerception::SightResult& sight = enemy.GetSight();
			ImGui::Text("Distance %.1f  Angle %.0f deg  %s%s",
				sight.distance, sight.angleDeg,
				sight.inCone ? "[in cone] " : "",
				sight.inNearSense ? "[near]" : "");
			ImGui::Text("Body visible: head %s  chest %s  knee %s",
				sight.bodyPointVisible[0] ? "o" : "x",
				sight.bodyPointVisible[1] ? "o" : "x",
				sight.bodyPointVisible[2] ? "o" : "x");
			ImGui::Text("Light at player %.2f  Flashlight seen %s",
				sight.sceneBrightness, sight.flashlightVisible ? "yes" : "no");
			ImGui::Text("Brightness %.2f  -> view distance %.1f",
				sight.brightness, sight.effectiveViewDistance);
			ImGui::Text("Score %.2f  %s", sight.score,
				sight.bodySeen ? "(body seen)" : (sight.lightGlimpse ? "(light only)" : ""));
		}

		// ---- 状態遷移の履歴(新しい順) ----
		if (ImGui::CollapsingHeader("Transitions", ImGuiTreeNodeFlags_DefaultOpen))
		{
			for (const Enemy::TransitionRecord& record : enemy.GetTransitionLog())
			{
				ImGui::Text("%6.1f  %s -> %s : %s", record.time,
					Enemy::GetStateName(record.from),
					Enemy::GetStateName(record.to),
					record.reason.c_str());
			}
			if (enemy.GetTransitionLog().empty())
			{
				ImGui::TextUnformatted("(none yet)");
			}
		}

		// ---- デバッグ操作 ----
		bool aiEnabled = enemy.IsAIEnabled();
		if (ImGui::Checkbox("AI enabled", &aiEnabled))
		{
			enemy.SetAIEnabled(aiEnabled);
		}
		ImGui::SameLine();
		if (ImGui::Button("Respawn##Enemy")) { enemy.Respawn(); }
		if (ImGui::Button("Patrol")) { enemy.ForceState(Enemy::State::Patrol, "debug button"); }
		ImGui::SameLine();
		if (ImGui::Button("Investigate player")) { enemy.ForceState(Enemy::State::Investigate, "debug button"); }
		ImGui::SameLine();
		if (ImGui::Button("Chase")) { enemy.ForceState(Enemy::State::Chase, "debug button"); }

		// ---- 調整用の数値 ----
		if (ImGui::CollapsingHeader("Perception settings"))
		{
			EnemyPerception::Settings& perception = enemy.GetPerceptionSettings();
			ImGui::SliderFloat("View distance", &perception.viewDistance, 2.0f, 30.0f);
			ImGui::SliderFloat("View half angle", &perception.viewHalfAngleDeg, 10.0f, 85.0f);
			ImGui::SliderFloat("Near sense distance", &perception.nearSenseDistance, 0.0f, 5.0f);
			ImGui::SliderFloat("Full brightness", &perception.fullBrightness, 0.1f, 2.0f);
			ImGui::SliderFloat("Dark view scale", &perception.darkViewScale, 0.1f, 1.0f);
			ImGui::SliderFloat("Dark visibility", &perception.darkVisibility, 0.0f, 1.0f);
			ImGui::SliderFloat("Flashlight brightness", &perception.beaconBrightness, 0.0f, 1.0f);
			ImGui::SliderFloat("In-beam brightness", &perception.beaconInBeamBrightness, 0.0f, 2.0f);
			ImGui::SliderFloat("Light glimpse score", &perception.lightGlimpseScore, 0.0f, 1.0f);
			ImGui::SliderFloat("Crouch factor", &perception.crouchFactor, 0.0f, 1.0f);
			ImGui::SliderFloat("Idle factor", &perception.idleFactor, 0.0f, 1.0f);
			ImGui::SliderFloat("Run factor", &perception.runFactor, 1.0f, 3.0f);
		}

		if (ImGui::CollapsingHeader("Suspicion settings"))
		{
			Enemy::Settings& edit = enemy.GetSettings();
			ImGui::SliderFloat("Gain", &edit.suspicionGain, 0.1f, 5.0f);
			ImGui::SliderFloat("Decay", &edit.suspicionDecay, 0.0f, 1.0f);
			ImGui::SliderFloat("Alert threshold", &edit.alertThreshold, 0.05f, edit.investigateThreshold - 0.05f);
			ImGui::SliderFloat("Investigate threshold", &edit.investigateThreshold, edit.alertThreshold + 0.05f, 0.95f);
			ImGui::SliderFloat("Light-only cap", &edit.lightOnlyCap, 0.0f, 1.0f);
			ImGui::SliderFloat("Look around time", &edit.lookAroundTime, 0.5f, 10.0f);
			ImGui::SliderFloat("Search time", &edit.searchTime, 0.5f, 15.0f);
			ImGui::SliderFloat("Lose sight time", &edit.loseSightTime, 0.2f, 6.0f);
		}

		if (ImGui::CollapsingHeader("Movement##Enemy"))
		{
			Enemy::Settings& edit = enemy.GetSettings();
			ImGui::SliderFloat("Walk speed##Enemy", &edit.walkSpeed, 0.5f, 8.0f);
			ImGui::SliderFloat("Investigate speed", &edit.investigateSpeed, 0.5f, 8.0f);
			ImGui::SliderFloat("Search speed", &edit.searchSpeed, 0.5f, 8.0f);
			ImGui::SliderFloat("Chase speed##Enemy", &edit.chaseSpeed, 0.5f, 10.0f);
			ImGui::SliderFloat("Acceleration##Enemy", &edit.acceleration, 1.0f, 40.0f);
			ImGui::SliderFloat("Turn speed##Enemy", &edit.turnSpeed, 1.0f, 30.0f);
			ImGui::SliderFloat("Repath interval", &edit.repathInterval, 0.1f, 3.0f);
			ImGui::SliderFloat("Patrol wait", &edit.patrolWait, 0.0f, 5.0f);
			ImGui::Text("Path: point %d / %d, %.2f left  (A* expanded %d of %d nodes)",
				static_cast<int>(enemy.GetPathIndex()),
				static_cast<int>(enemy.GetPath().size()),
				enemy.GetRemainingPathLength(),
				waypoints.GetLastExpandedCount(),
				static_cast<int>(waypoints.GetNodes().size()));
		}

		if (ImGui::CollapsingHeader("View##Enemy", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox("Show vision", &m_EnemyView.showVision);
			ImGui::SameLine();
			ImGui::Checkbox("Show path", &m_EnemyView.showPath);
			ImGui::SameLine();
			ImGui::Checkbox("Show waypoints", &m_EnemyView.showWaypoints);
		}
	}
	ImGui::End();
}
void GameDebugUI::DrawPlayer(Player& player, const RaycastHit* forwardHit)
{
	ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Player"))
	{
		ImGui::TextUnformatted("WASD / Arrows: move  Shift: run  C: crouch  F: light");

		const auto& position = player.GetTransform().position;
		ImGui::Text("State: %s", Player::GetMoveStateName(player.GetMoveState()));
		ImGui::Text("Position: %.2f, %.2f, %.2f", position.x, position.y, position.z);
		ImGui::Text("Speed: %.2f  Height: %.2f",
			player.GetHorizontalSpeed(), player.GetCurrentHeight());
		ImGui::Text("Grounded: %s  Stand blocked: %s",
			player.IsGrounded() ? "yes" : "no",
			player.IsStandBlocked() ? "yes" : "no");
		ImGui::Text("Flashlight: %s", player.IsFlashlightOn() ? "on" : "off");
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

		ImGui::Checkbox("Flash held by player", &m_Lighting.flashHeldByPlayer);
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
