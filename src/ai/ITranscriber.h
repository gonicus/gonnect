#pragma once

#include <QString>
#include <QtPlugin>
#include <functional>
#include <memory>

#define ITranscriberFactory_iid "de.gonicus.gonnect.ITranscriberFactory/1"

// Speech to text transcriber, continuous 16 kHz mono float stream. Not thread-safe.
class ITranscriber
{
public:
    static constexpr int SampleRate = 16000;

    using FinalResultCallback = std::function<void(const QString &text, double start, double end)>;

    virtual ~ITranscriber() = default;

    // Samples in [-1, 1] at SampleRate - runs the network synchronously
    virtual void accept(const float *samples, int count) = 0;

    // End of input: decode and report what is still buffered, then start over
    virtual void flush() = 0;
};

// Capability of the AI plugin
class ITranscriberFactory
{
public:
    virtual ~ITranscriberFactory() = default;

    // Loads the model
    virtual std::unique_ptr<ITranscriber>
        createTranscriber(ITranscriber::FinalResultCallback onFinalResult,
                                  QString *description, QString *error) const = 0;
};

Q_DECLARE_INTERFACE(ITranscriberFactory, ITranscriberFactory_iid)
