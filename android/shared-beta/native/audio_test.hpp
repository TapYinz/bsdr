// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <set>
#include <chrono>
class AudioTest {
    std::thread worker;
    std::atomic<bool> cancel{false},busy{false};
    std::mutex mutex;
    std::string completed,permissionOffer;
    std::set<std::string> observedDenied;
    std::chrono::steady_clock::time_point nextObservation{};
public:
    ~AudioTest();
    bool start(int volume,bool muted);
    void observeAccess();
    std::string takeResult();
    std::string takePermissionOffer();
    bool changeAccess(const std::string& action,const std::string& card);
    bool active() const {return busy.load();}
};
