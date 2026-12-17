#include "audiosession.h"

#include "audiooutput.h"
#include "powerdaudiolease.h"

namespace {

const int kPulsePollMs = 500;
const int kPulsePolls = 30;

} // namespace

AudioSession::AudioSession(PowerdAudioLease *lease, AudioOutput *output,
                           QObject *parent)
    : QObject(parent), m_lease(lease), m_output(output)
{
    m_pulsePoll.setSingleShot(true);
    m_pulsePoll.setInterval(kPulsePollMs);
    connect(&m_pulsePoll, &QTimer::timeout, this, &AudioSession::pollPulse);
    connect(m_lease, &PowerdAudioLease::heldChanged, this,
            &AudioSession::onHeldChanged);
    connect(m_lease, &PowerdAudioLease::acquireFailed, this, [this] {
        if (m_state == Starting)
            fail(QStringLiteral("no-lease"));
    });
    connect(m_output, &AudioOutput::prepared, this, [this] {
        if (m_state == Starting)
            setState(Ready);
    });
    connect(m_output, &AudioOutput::prepareFailed, this,
            [this](const QString &error) {
        if (m_state == Starting)
            fail(error);
    });
}

void AudioSession::start()
{
    if (m_state == Starting || m_state == Ready)
        return;
    ++m_generation;
    setState(Starting);
    if (m_lease->held())
        onHeldChanged(true);
    else
        m_lease->acquire(QStringLiteral("music"), kLeaseTtlMs);
}

void AudioSession::stop()
{
    ++m_generation;
    m_pulsePoll.stop();
    m_output->cancel();
    // The state leaves Starting/Ready first so the lease signal is ignored.
    setState(Idle);
    m_lease->release();
}

void AudioSession::reprepare()
{
    if (m_state != Starting && m_state != Ready)
        return;
    ++m_generation;
    m_pulsePoll.stop();
    m_output->cancel();
    setState(Starting);
    // Still waiting for powerd: the grant resumes from here on its own.
    if (m_lease->held())
        onHeldChanged(true);
}

void AudioSession::onHeldChanged(bool held)
{
    if (held) {
        if (m_state == Starting) {
            m_pulsePollsLeft = kPulsePolls;
            pollPulse();
        } else if (m_state == Idle || m_state == Failed) {
            // Nobody is waiting for this grant (a reacquire that raced a
            // stop or a failure): give it back, or it is renewed forever.
            m_lease->release();
        }
        return;
    }
    if (m_state == Ready && m_lease->idleRevoked()) {
        // powerd found nothing playing and reclaimed the audio stack. That is
        // not an error: the next play brings it back.
        ++m_generation;
        m_pulsePoll.stop();
        m_output->cancel();
        setState(Idle);
        emit reclaimed();
        return;
    }
    // powerd dropped the lease (expired, restarted) while we relied on it.
    if (m_state == Starting || m_state == Ready)
        fail(QStringLiteral("lease-lost"));
}

void AudioSession::pollPulse()
{
    if (m_state != Starting)
        return;
    const quint64 generation = m_generation;
    AudioOutput::runPactl(this, {QStringLiteral("info")},
                          [this, generation](int code, const QString &) {
        if (generation != m_generation || m_state != Starting)
            return;
        if (code == 0) {
            m_output->prepare();
            return;
        }
        if (--m_pulsePollsLeft <= 0) {
            fail(QStringLiteral("no-audio"));
            return;
        }
        m_pulsePoll.start();
    });
}

void AudioSession::fail(const QString &error)
{
    ++m_generation;
    m_pulsePoll.stop();
    m_output->cancel();
    setState(Failed, error);
    // A failed session must not keep the audio stack (and battery) alive.
    m_lease->release();
}

void AudioSession::setState(State state, const QString &error)
{
    if (m_state == state && m_error == error)
        return;
    m_state = state;
    m_error = error;
    emit stateChanged();
}
