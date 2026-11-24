/* SPDX-License-Identifier: GPL-2.0-only
 * Verbatim read-entry function from the pinned Pad2 kernel source
 * ad6e8cb38de326d4116d39ac00f854dc58d0eb6a08e4fcac100c521f55c48022.
 * Host reference only; no firmware inclusion.
 */
typedef UINT8 u8;typedef UINT32 u32;
#define REG_FIFO_DATA_START 0x4b
#define REG_FIFO_DATA_END 0xbf
#define FIFO_SIZE 117
#define FIFO_ENTRY_SIZE 4
struct pmic_pon_log_entry {u8 state,event,data1,data0;};
struct nvmem_device {unsigned bank;};
struct pmic_pon_log_dev {unsigned sdam_fifo_count;struct nvmem_device **nvmem;};
static int nvmem_device_read(struct nvmem_device *d,int at,int count,u8 *out){
 assert(d->bank<2&&at>=0x4b&&at+count<=0xc0);
 memcpy(out,mPon[d->bank]+(at-0x4b),(size_t)count);return count;
}
static int pad2_reference_pon_read_entry(struct pmic_pon_log_dev *pon_dev,
		u32 entry_start_index, struct pmic_pon_log_entry *entry)
{
	u8 *buf = (u8 *)entry;
	int ret, len, fifo_total_size, entry_start_sdam, entry_start_addr, i;

	fifo_total_size = FIFO_SIZE * pon_dev->sdam_fifo_count;
	entry_start_index = entry_start_index % fifo_total_size;
	entry_start_sdam = entry_start_index / FIFO_SIZE;
	entry_start_addr = (entry_start_index % FIFO_SIZE)
				+ REG_FIFO_DATA_START;

	if (entry_start_addr + FIFO_ENTRY_SIZE - 1 > REG_FIFO_DATA_END) {
		/* The entry continues beyond the end of this SDAM */
		len = FIFO_SIZE - (entry_start_index % FIFO_SIZE);
		ret = nvmem_device_read(pon_dev->nvmem[entry_start_sdam],
					entry_start_addr, len, buf);
		if (ret < 0)
			return ret;
		i = (entry_start_sdam + 1) % pon_dev->sdam_fifo_count;
		ret = nvmem_device_read(pon_dev->nvmem[i], REG_FIFO_DATA_START,
					FIFO_ENTRY_SIZE - len, &buf[len]);
	} else {
		ret = nvmem_device_read(pon_dev->nvmem[entry_start_sdam],
					entry_start_addr, FIFO_ENTRY_SIZE, buf);
	}

	return ret;
}

