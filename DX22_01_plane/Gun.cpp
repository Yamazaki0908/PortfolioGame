#include "Gun.h"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr float kDegToRad = 3.14159265f / 180.0f;
}

void Gun::Reset()
{
	m_Magazine = m_Settings.magazineSize;
	m_Reserve = m_Settings.startReserve;
	m_Cooldown = 0.0f;
	m_ReloadTimer = 0.0f;
	m_Focus = 0.0f;
	m_Flash = 0.0f;
	m_HitMarker = 0.0f;
}

void Gun::Update(float deltaTime, bool aiming, bool moving)
{
	m_Cooldown = (std::max)(0.0f, m_Cooldown - deltaTime);
	m_Flash = (std::max)(0.0f, m_Flash - deltaTime);
	m_HitMarker = (std::max)(0.0f, m_HitMarker - deltaTime);

	// ---- リロード: 時間が来たら、予備からマガジンへ入れる ----
	if (m_ReloadTimer > 0.0f)
	{
		m_ReloadTimer -= deltaTime;
		if (m_ReloadTimer <= 0.0f)
		{
			m_ReloadTimer = 0.0f;
			const int wanted = m_Settings.magazineSize - m_Magazine;
			const int moved = m_Settings.infiniteAmmo ? wanted : (std::min)(wanted, m_Reserve);
			m_Magazine += moved;
			if (!m_Settings.infiniteAmmo)
			{
				m_Reserve -= moved;
			}
		}
	}

	// ---- 狙いの絞り: 構えている間はだんだん絞れる。歩くと上限が下がる。下ろすと最初から ----
	if (!aiming)
	{
		m_Focus = 0.0f;
		return;
	}
	const float limit = moving ? m_Settings.movingFocusMax : 1.0f;
	if (m_Focus < limit)
	{
		m_Focus = (std::min)(limit, m_Focus + deltaTime / (std::max)(m_Settings.focusTime, 0.01f));
	}
	else
	{
		// 歩き出したときは、上限まで少しずつ戻る(いきなり広がらない)
		m_Focus = (std::max)(limit, m_Focus - deltaTime * 2.0f);
	}
}

Gun::FireResult Gun::TryFire()
{
	if (m_Cooldown > 0.0f || m_ReloadTimer > 0.0f)
	{
		return FireResult::NotReady;
	}
	if (m_Magazine <= 0)
	{
		m_Cooldown = m_Settings.fireInterval; // 引き金を連打しても、カチッは間隔をあける
		return FireResult::Empty;
	}
	if (!m_Settings.infiniteAmmo)
	{
		--m_Magazine;
	}
	m_Cooldown = m_Settings.fireInterval;
	m_Focus = (std::max)(0.0f, m_Focus - m_Settings.shotFocusLoss);
	m_Flash = m_Settings.flashDuration;
	++m_ShotSerial;
	return FireResult::Fired;
}

bool Gun::StartReload()
{
	if (m_ReloadTimer > 0.0f || m_Magazine >= m_Settings.magazineSize ||
		(m_Reserve <= 0 && !m_Settings.infiniteAmmo))
	{
		return false;
	}
	m_ReloadTimer = (std::max)(m_Settings.reloadTime, 0.01f);
	return true;
}

float Gun::GetReloadProgress() const
{
	if (m_ReloadTimer <= 0.0f)
	{
		return 0.0f;
	}
	return 1.0f - m_ReloadTimer / (std::max)(m_Settings.reloadTime, 0.01f);
}

float Gun::GetSpreadRadians() const
{
	const float degrees = m_Settings.spreadMaxDeg +
		(m_Settings.spreadMinDeg - m_Settings.spreadMaxDeg) * m_Focus;
	return degrees * kDegToRad;
}

float Gun::GetFlashAmount() const
{
	return m_Settings.flashDuration > 0.0f ? m_Flash / m_Settings.flashDuration : 0.0f;
}

float Gun::GetHitMarkerAmount() const
{
	return m_Settings.hitMarkerTime > 0.0f ? m_HitMarker / m_Settings.hitMarkerTime : 0.0f;
}
