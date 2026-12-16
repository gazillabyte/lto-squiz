// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_config.h
 * @brief Load, validate and save the portable scanner YAML configuration.
 * @details Uses yaml-cpp with explicit key validation to reject unknown or duplicate settings before device access. CM updates default off independently of tape movement; optional Squiz barcode patches are bounded to ten ASCII bytes. Report and certificate paths resolve relative to the YAML file, while passwords remain environment-sourced.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "scsi_device.h"
#include <filesystem>
#include <optional>
namespace squiz::cli {
struct DriveConfig {std::string device;int element{-1};bool confirmed_mapping{};};
struct Config {
    std::string changer,barcode_filter{"*"},output_dir{"cm-reports"},log_file;
    std::vector<DriveConfig> drives;
    bool read_only{true},move_media{true},continue_on_error{},allow_startup_unload{},allow_full_load{};
    std::optional<std::string> cm_barcode;
    unsigned timeout{300};
    int transport_element{-1};
    std::string url,user,password_env{"LTO_SQUIZ_PASSWORD"},ca_bundle,unassigned_url;
};
Config load_config(const std::filesystem::path& path);
void save_config(const Config& config,const std::filesystem::path& path);
void validate_config(const Config& config);
/** @brief Describe planned operations before opening any drive or changer.
 * @return User-facing lines naming devices, mappings, permissions and destinations.
 * @note HTTP credentials and endpoint values are deliberately excluded.
 */
std::vector<std::string> describe_plan(const Config& config);
struct DiscoveredDevice {std::string path;scsi::Inquiry info;std::string error;};
std::vector<DiscoveredDevice> discover_devices();
int configure_interactive();
}
