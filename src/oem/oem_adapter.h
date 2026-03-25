#pragma once

#include <memory>
#include <string>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// OEM-specific vehicle signal mapping
struct VehicleSignals {
    float cabinTemperatureCelsius = 0.0f;
    float outsideTemperatureCelsius = 0.0f;
    float vehicleSpeedKmh = 0.0f;
    int32_t passengerCount = 1;
    bool ignitionOn = false;
    bool childSeatOccupied = false;
    std::string geoCluster;
    float stressLevel = 0.0f;
    DriverMood driverMood = DriverMood::NEUTRAL;
    LightLevel lightLevel = LightLevel::UNKNOWN;
};

// OEM Adapter Interface - abstracts vehicle platform differences
// Supports SA8650P and other Qualcomm automotive platforms
class OemAdapter {
public:
    virtual ~OemAdapter() = default;

    // Initialize adapter with OEM-specific configuration
    virtual ErrorCode initialize(const Config& config) = 0;

    // Read current vehicle signals
    virtual VehicleSignals readVehicleSignals() const = 0;

    // Check if ignition is on
    virtual bool isIgnitionOn() const = 0;

    // Get vehicle identification
    virtual std::string getVehicleId() const = 0;

    // Get current user ID (from seat/key/face recognition)
    virtual UserId getCurrentUserId() const = 0;

    // Get current trip chain ID
    virtual TripChainId getCurrentTripId() const = 0;

    // Get data directory path (platform-specific)
    virtual std::string getDataDirectory() const = 0;

    // Get key storage path (HSM or file-based)
    virtual std::string getKeyStoragePath() const = 0;

    // Report DTC to vehicle diagnostic system
    virtual void reportDtc(int32_t dtcCode, int32_t severity,
                            const std::string& message) = 0;

    // Factory method
    static std::unique_ptr<OemAdapter> create(const std::string& adapterName);
};

// Default OEM Adapter - for development and testing
class DefaultOemAdapter : public OemAdapter {
public:
    ErrorCode initialize(const Config& config) override;
    VehicleSignals readVehicleSignals() const override;
    bool isIgnitionOn() const override;
    std::string getVehicleId() const override;
    UserId getCurrentUserId() const override;
    TripChainId getCurrentTripId() const override;
    std::string getDataDirectory() const override;
    std::string getKeyStoragePath() const override;
    void reportDtc(int32_t dtcCode, int32_t severity,
                    const std::string& message) override;

private:
    Config config_;
    bool initialized_ = false;
};

// SA8650P OEM Adapter - for Qualcomm SA8650P platform
class Sa8650pOemAdapter : public OemAdapter {
public:
    ErrorCode initialize(const Config& config) override;
    VehicleSignals readVehicleSignals() const override;
    bool isIgnitionOn() const override;
    std::string getVehicleId() const override;
    UserId getCurrentUserId() const override;
    TripChainId getCurrentTripId() const override;
    std::string getDataDirectory() const override;
    std::string getKeyStoragePath() const override;
    void reportDtc(int32_t dtcCode, int32_t severity,
                    const std::string& message) override;

private:
    Config config_;
    bool initialized_ = false;
};

} // namespace neuromem
