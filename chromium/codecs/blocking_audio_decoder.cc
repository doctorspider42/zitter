// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
#include "zitter_codecs/blocking_audio_decoder.h"

#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/synchronization/waitable_event.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "media/base/audio_buffer.h"
#include "media/base/audio_decoder_config.h"
#include "media/base/decoder_buffer.h"
#include "media/base/media_util.h"
#include "media/mojo/clients/mojo_audio_decoder.h"
#include "media/mojo/mojom/audio_decoder.mojom.h"
#include "media/mojo/mojom/interface_factory.mojom.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "third_party/blink/public/common/thread_safe_browser_interface_broker_proxy.h"
#include "third_party/blink/public/platform/platform.h"

namespace zitter_codecs {

namespace {

using Buffers = std::vector<scoped_refptr<media::DecoderBuffer>>;
using Output = std::vector<scoped_refptr<media::AudioBuffer>>;

// A thread of its own: callers block pool threads, so replies that needed a
// pool thread too could wait forever.
scoped_refptr<base::SingleThreadTaskRunner> DecoderThread() {
  static const base::NoDestructor<scoped_refptr<base::SingleThreadTaskRunner>>
      runner(base::ThreadPool::CreateSingleThreadTaskRunner(
          {base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
          base::SingleThreadTaskRunnerThreadMode::DEDICATED));
  return *runner;
}

// Lives on DecoderThread().
class GpuDecoder {
 public:
  void Initialize(const media::AudioDecoderConfig& config,
                  media::AudioDecoder::InitCB done) {
    blink::Platform::Current()->GetBrowserInterfaceBroker()->GetInterface(
        factory_.BindNewPipeAndPassReceiver());
    mojo::PendingRemote<media::mojom::AudioDecoder> remote;
    factory_->CreateAudioDecoder(remote.InitWithNewPipeAndPassReceiver());
    decoder_ = std::make_unique<media::MojoAudioDecoder>(
        DecoderThread(), &media_log_, std::move(remote));
    // base::Unretained is safe: `this` owns `decoder_`.
    decoder_->Initialize(
        config, nullptr, std::move(done),
        base::BindRepeating(&GpuDecoder::OnOutput, base::Unretained(this)),
        base::DoNothing());
  }

  // `buffers` ends with the end of stream buffer.
  void Decode(Buffers buffers,
              Output* output,
              media::AudioDecoder::DecodeCB done) {
    buffers_ = std::move(buffers);
    next_ = 0;
    output_ = output;
    done_ = std::move(done);
    DecodeNext();
  }

 private:
  void DecodeNext() {
    decoder_->Decode(
        std::move(buffers_[next_++]),
        base::BindOnce(&GpuDecoder::OnDecoded, base::Unretained(this)));
  }

  void OnDecoded(media::DecoderStatus status) {
    if (status.is_ok() && next_ < buffers_.size()) {
      DecodeNext();
      return;
    }
    buffers_.clear();
    output_ = nullptr;
    std::move(done_).Run(std::move(status));
  }

  void OnOutput(scoped_refptr<media::AudioBuffer> buffer) {
    if (output_) {
      output_->push_back(std::move(buffer));
    }
  }

  media::NullMediaLog media_log_;
  mojo::Remote<media::mojom::InterfaceFactory> factory_;
  std::unique_ptr<media::MojoAudioDecoder> decoder_;
  Buffers buffers_;
  size_t next_ = 0;
  raw_ptr<Output> output_ = nullptr;
  media::AudioDecoder::DecodeCB done_;
};

class BlockingAudioDecoder final : public media::AudioDecoder {
 public:
  BlockingAudioDecoder() : runner_(DecoderThread()) {}
  ~BlockingAudioDecoder() override {
    runner_->DeleteSoon(FROM_HERE, std::move(decoder_));
  }

  void Initialize(const media::AudioDecoderConfig& config,
                  media::CdmContext* cdm_context,
                  InitCB init_cb,
                  const OutputCB& output_cb,
                  const media::WaitingCB& waiting_cb) override {
    output_cb_ = output_cb;
    std::move(init_cb).Run(RunAndWait(base::BindOnce(
        &GpuDecoder::Initialize, base::Unretained(decoder_.get()), config)));
  }

  void Decode(scoped_refptr<media::DecoderBuffer> buffer,
              DecodeCB decode_cb) override {
    const bool flush = buffer->end_of_stream();
    pending_.push_back(std::move(buffer));
    if (!flush) {
      std::move(decode_cb).Run(media::OkStatus());
      return;
    }
    Output output;
    auto status = RunAndWait(base::BindOnce(
        &GpuDecoder::Decode, base::Unretained(decoder_.get()),
        std::exchange(pending_, {}), base::Unretained(&output)));
    for (auto& audio : output) {
      output_cb_.Run(std::move(audio));
    }
    std::move(decode_cb).Run(std::move(status));
  }

  void Reset(base::OnceClosure closure) override {
    pending_.clear();
    std::move(closure).Run();
  }

  media::AudioDecoderType GetDecoderType() const override {
    return media::AudioDecoderType::kMojo;
  }

 private:
  // Runs `task` on the decoder thread and waits for the status it reports.
  // The decoder also reports when the GPU process goes away.
  media::DecoderStatus RunAndWait(
      base::OnceCallback<void(base::OnceCallback<void(media::DecoderStatus)>)>
          task) {
    media::DecoderStatus result = media::OkStatus();
    base::WaitableEvent done;
    runner_->PostTask(
        FROM_HERE,
        base::BindOnce(std::move(task),
                       base::BindOnce(
                           [](media::DecoderStatus* result,
                              base::WaitableEvent* done,
                              media::DecoderStatus status) {
                             *result = std::move(status);
                             done->Signal();
                           },
                           base::Unretained(&result), base::Unretained(&done))));
    done.Wait();
    return result;
  }

  const scoped_refptr<base::SingleThreadTaskRunner> runner_;
  std::unique_ptr<GpuDecoder> decoder_ = std::make_unique<GpuDecoder>();
  OutputCB output_cb_;
  Buffers pending_;
};

}  // namespace

std::unique_ptr<media::AudioDecoder> CreateBlockingGpuAudioDecoder() {
  return std::make_unique<BlockingAudioDecoder>();
}

}  // namespace zitter_codecs
