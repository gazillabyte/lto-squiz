// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cm_update_scsi.cpp
 * @brief Adapt libsquiz verified updates to the SCSI tape-drive transport.
 * @details Provides fresh READ ATTRIBUTE snapshots to the shared updater and sends its payload through the dedicated Squiz Data-Out operation. A non-good SCSI status is reported once with sense information; programming is not retried, and the caller retains responsibility for reservations, loaded media and subsequent cleanup.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cm_update_scsi.h"
namespace squiz::scsi {
MamAttributes update_application(Device& drive,const MamAttributes& expected,
    const ApplicationUpdate& update,unsigned timeout){
    return update_mam_application(expected,update,[&]{return CmDecoder{}.parse_mam_attributes(read_attributes(drive));},
        [&](const auto& payload){
            const auto reply=drive.write_squiz(payload,timeout,update.requested);
            if(reply.status!=0)throw Error("Squiz WRITE ATTRIBUTE failed; no retry attempted, inspect cartridge before another update",decode_sense(reply.sense));
        });
}
}
