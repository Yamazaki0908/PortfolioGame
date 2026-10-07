#include "GameDebugUI.h"

#include "imgui.h"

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
