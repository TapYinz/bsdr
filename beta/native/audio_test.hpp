// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
class AudioTest {
    std::thread worker;
    std::atomic<bool> cancel{false},busy{false};
    std::mutex mutex;
    std::string completed;
public:
    ~AudioTest();
    bool start(int volume,bool muted);
    std::string takeResult();
    bool active() const {return busy.load();}
};
