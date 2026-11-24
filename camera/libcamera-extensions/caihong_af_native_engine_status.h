/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstdint>
namespace libcamera::caihong {
/* MapFocusStatsInfo6252C output prefix at6279C..627B8. The wrapper
 * binds output10 to base+10768; adapter217C6DC copies its first20bytes
 * to AFAlgoOutput0. Thus output status is context+88 without remapping.
 * Distance fields and physical lens position are separate contracts.
 */
struct NativeAfEngineStatus {
 struct Prefix {uint32_t flag,status;};
 static Prefix publish(uint32_t status){return {status==2,status};}
};
}
