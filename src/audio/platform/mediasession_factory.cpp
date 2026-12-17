// SPDX-License-Identifier: MIT
#include "mediasession.h"
#if defined(ABP_HAVE_MPRIS)
#include "mpris.h"
#endif
#if defined(ABP_HAVE_MAC_MEDIASESSION)
#include "mac/mediasession_mac.h"
#endif
#if defined(ABP_HAVE_SMTC)
#include "win/smtc.h"
#endif

namespace abp {

IPlatformMediaSession *createPlatformMediaSession(QObject *parent)
{
#if defined(ABP_HAVE_MPRIS)
    return new MprisMediaSession(QString(), parent);
#elif defined(ABP_HAVE_MAC_MEDIASESSION)
    return new MacMediaSession(parent);
#elif defined(ABP_HAVE_SMTC)
    return new SmtcMediaSession(parent);
#else
    Q_UNUSED(parent);
    return nullptr;
#endif
}

} // namespace abp
