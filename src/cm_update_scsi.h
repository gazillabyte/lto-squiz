// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cm_update_scsi.h
 * @brief Adapt libsquiz verified updates to the SCSI tape-drive transport.
 * @details Provides fresh READ ATTRIBUTE snapshots to the shared updater and sends its payload through the dedicated Squiz Data-Out operation. A non-good SCSI status is reported once with sense information; programming is not retried, and the caller retains responsibility for reservations, loaded media and subsequent cleanup.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "scsi_device.h"
#include <squiz/application_data.hpp>
namespace squiz::scsi {
/** @brief Bridge a loaded reserved drive to libsquiz verified MAM updates.
 * @param drive Caller-owned drive kept loaded and exclusively held throughout.
 * @param expected Complete original MAM attributes, including cartridge identity.
 * @param update Explicit permission, scan metadata and optional registration patch.
 * @param timeout Maximum seconds for the single programming command.
 * @return Fresh verified attributes; no write retry or automatic rollback occurs.
 * @throws std::exception On consent, ownership, stale data, SCSI or readback errors.
 */
MamAttributes update_application(Device& drive,const MamAttributes& expected,
    const ApplicationUpdate& update,unsigned timeout);
}
