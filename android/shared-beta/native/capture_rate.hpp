#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
inline const std::vector<std::string>& bsdrSampleRates(){static const std::vector<std::string> rates{"Auto","1.024","1.536","2.048","2.4","2.56","2.88","3.2"};return rates;}
inline uint32_t bsdrSampleRateHz(const std::string& rate){for(const auto& r:bsdrSampleRates())if(rate==r)return r=="Auto"?0U:static_cast<uint32_t>(std::stod(r)*1000000.0+0.5);throw std::invalid_argument("Choose Auto or a supported sample rate");}
