// SPDX-License-Identifier: MIT
#include "routing_audio_output.h"
#include "cast_audio_output.h"

namespace abp::cast {

RoutingAudioOutput::RoutingAudioOutput(abp::IAudioOutput *local, CastAudioOutput *cast, QObject *parent)
    : IAudioOutput(parent), m_local(local), m_cast(cast), m_castBase(cast), m_active(local)
{
    relay(m_local);
    relay(m_castBase);
}

// Every signal of `from` is passed on only while `from` is the active output.
void RoutingAudioOutput::relay(abp::IAudioOutput *from)
{
    using O = abp::IAudioOutput;
    connect(from, &O::positionChanged, this, [this, from](qint64 ms) { if (from == m_active) emit positionChanged(ms); });
    connect(from, &O::finished, this, [this, from] { if (from == m_active) emit finished(); });
    connect(from, &O::bufferingChanged, this, [this, from](bool b) { if (from == m_active) emit bufferingChanged(b); });
    connect(from, &O::errorOccurred, this, [this, from](const QString &m) { if (from == m_active) emit errorOccurred(m); });
    connect(from, &O::playStateChangedExternally, this, [this, from](bool p) { if (from == m_active) emit playStateChangedExternally(p); });
    connect(from, &O::notice, this, [this, from](const QString &t) { if (from == m_active) emit notice(t); });
    connect(from, &O::capabilitiesChanged, this, [this, from] { if (from == m_active) emit capabilitiesChanged(); });
}

void RoutingAudioOutput::routeToCast()
{
    if (casting()) return;
    const qint64 pos = m_local->positionMs();
    m_active = m_castBase;           // the old output's last words (a position 0 on stop) are dropped from here on
    m_cast->setActive(true);
    m_local->stop();
    emit routeChanged(pos, true);
}

void RoutingAudioOutput::routeToLocal(bool keepPlaying)
{
    if (!casting()) return;
    const qint64 pos = m_cast->positionMs();
    m_active = m_local;
    m_cast->stop();
    m_cast->setActive(false);
    emit routeChanged(pos, keepPlaying);
}

} // namespace abp::cast
