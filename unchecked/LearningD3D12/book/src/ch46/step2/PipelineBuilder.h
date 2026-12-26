#pragma once

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <stop_token>
#include <thread>
#include <vector>

// PSOを、裏のスレッドで作る。頼んだ側は、待たずに続けられる。
class PipelineBuilder
{
public:
    using Pipeline = Microsoft::WRL::ComPtr<ID3D12PipelineState>;

    explicit PipelineBuilder(std::size_t threadCount);

    // createを、裏で呼ぶ。createが使う物は、終わるまで生きていること。
    // 例外は、結果を受け取るときに投げ直される。
    std::future<Pipeline> Request(std::function<Pipeline()> create);

private:
    void Work(std::stop_token stop);

    std::mutex mutex_; // requests_を守る
    std::condition_variable_any added_;
    std::queue<std::packaged_task<Pipeline()>> requests_;
    std::vector<std::jthread> threads_; // 最後に宣言し、上の値より先に終わらせる
};
