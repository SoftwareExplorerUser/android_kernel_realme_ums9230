// SPDX-License-Identifier: GPL-2.0-only
/*
 * spreadtrum create in 2021/11/19
 *
 * ufs health report for vendor
 *
 * Base on YMTC
 */
#include <linux/errno.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/blk_types.h>

#include <scsi/scsi.h>
#include <scsi/scsi_cmnd.h>
#include <scsi/scsi_device.h>
#include <scsi/scsi_host.h>
#include <scsi/scsi_request.h>
#include <scsi/scsi_common.h>
#include "ufs_quirks.h"

#include "ufshcd.h"
#include "ufs-sprd.h"
#include "ufs-sysfs.h"
#include "ufs-sprd-health-device.h"

#define WRITE_BUFFER_LEN	0x2c
#define READ_BUFFER_LEN	0x1000
#define READ_SAMSUNG_BUFFER_LEN	0x200
#define READ_YMTC_BUFFER_LEN	0x200
#define READ_SKHYNIX_BUFFER_LEN	0x6E


struct _ufshealth_data {
	u8 buf[4096];
};

static struct _ufshealth_data ufshealth_data;

static int vendor_scsi_execute_custom(struct scsi_device *sdev, const unsigned char *cmd,
		 int data_direction, void *buffer, unsigned int bufflen,
		 unsigned char *sense, struct scsi_sense_hdr *sshdr,
		 int timeout, int retries, u64 flags, req_flags_t rq_flags,
		 int *resid)
{
	struct request *req;
	struct scsi_request *rq;
	int ret;
	struct ufs_hba *hba;

	if (!sdev || !sdev->host || !cmd)
		return -EINVAL;

	hba = shost_priv(sdev->host);
	if (hba->dev_info.wmanufacturerid == UFS_VENDOR_SAMSUNG && cmd[0] == 0xC0)
		;
	else if (hba->dev_info.wmanufacturerid == UFS_VENDOR_YMTC &&
		 cmd[0] == READ_BUFFER)
		;
	else if (hba->dev_info.wmanufacturerid == UFS_VENDOR_SKHYNIX && cmd[0] == 0xD0)
		;
	else
		return -EOPNOTSUPP;
	req = blk_get_request(sdev->request_queue,
			data_direction == DMA_TO_DEVICE ?
			REQ_OP_DRV_OUT : REQ_OP_DRV_IN,
			(rq_flags & RQF_PM) ? BLK_MQ_REQ_PM : 0);

	if (IS_ERR(req))
		return PTR_ERR(req);

	if (bufflen) {
		ret = blk_rq_map_kern(sdev->request_queue, req,
				      buffer, bufflen, GFP_NOIO);
		if (ret)
			goto out;
	}

	rq = scsi_req(req);
	rq->cmd_len = 16;

	memcpy(rq->cmd, cmd, rq->cmd_len);
	rq->retries = retries;
	req->timeout = timeout;
	req->cmd_flags |= flags;
	req->rq_flags |= rq_flags | RQF_QUIET;

	blk_execute_rq(NULL, req, 1);

	if (unlikely(rq->resid_len > 0 && rq->resid_len <= bufflen))
		memset(buffer + (bufflen - rq->resid_len), 0, rq->resid_len);

	if (resid)
		*resid = rq->resid_len;

	if (sense && rq->sense_len)
		memcpy(sense, rq->sense, SCSI_SENSE_BUFFERSIZE);

	if (sshdr)
		scsi_normalize_sense(rq->sense, rq->sense_len, sshdr);

	ret = rq->result;

out:
	blk_put_request(req);
	return ret;
}

static u64 get_sprd_u64_buf(int data)
{
	u8 temp_0 = *((u8 *)(&ufshealth_data.buf[data]));
	u8 temp_1 = *((u8 *)(&ufshealth_data.buf[data+1]));
	u8 temp_2 = *((u8 *)(&ufshealth_data.buf[data+2]));
	u8 temp_3 = *((u8 *)(&ufshealth_data.buf[data+3]));
	u8 temp_4 = *((u8 *)(&ufshealth_data.buf[data+4]));
	u8 temp_5 = *((u8 *)(&ufshealth_data.buf[data+5]));
	u8 temp_6 = *((u8 *)(&ufshealth_data.buf[data+6]));
	u8 temp_7 = *((u8 *)(&ufshealth_data.buf[data+7]));

	u64 real_val = 0;

	real_val = (u64)temp_7 | ((u64)temp_6 << 8) | ((u64)temp_5 << 16) | ((u64)temp_4 << 24) |
                 ((u64)temp_3 << 32) | ((u64)temp_2 << 40) | ((u64)temp_1 << 48) | ((u64)temp_0 << 56) ;

	return real_val;
}

static u16 get_sprd_u16_buf(int data)
{
	u8 temp_0 = *((u8 *)(&ufshealth_data.buf[data]));
	u8 temp_1 = *((u8 *)(&ufshealth_data.buf[data+1]));
	u16 real_val = 0;

	real_val = temp_1 | (temp_0 << 8);

	return real_val;
}

static u32 get_sprd_u32_buf(int data)
{
	u8 temp_0 = *((u8 *)(&ufshealth_data.buf[data]));
	u8 temp_1 = *((u8 *)(&ufshealth_data.buf[data+1]));
	u8 temp_2 = *((u8 *)(&ufshealth_data.buf[data+2]));
	u8 temp_3 = *((u8 *)(&ufshealth_data.buf[data+3]));
	u32 real_val = 0;

	real_val = temp_3 | (temp_2 << 8) |
			(temp_1 << 16) | (temp_0 << 24);

	return real_val;
}

static u8 get_sprd_u8_buf(int data)
{
	u8 temp_0 = *((u8 *)(&ufshealth_data.buf[data]));
	return temp_0;
}

static void get_ufshealth_data(u8 *data, int buffer_len)
{
	memcpy(&ufshealth_data.buf[0], data, buffer_len);
}

#define UFS_HEALTH_DEVICE(name)	\
static int sprd_##name##_show(int data)	\
{	\
	return  get_sprd_u32_buf(data);	\
}

#define UFS_SAMSUNG_HEALTH_DEVICE(name)	\
static u8 sprd_##name##_show(int data)	\
{	\
	return  get_sprd_u8_buf(data);	\
}

#define UFS_U16_HEALTH_DEVICE(name)	\
static u16 sprd_##name##_show(int data)	\
{	\
	return  get_sprd_u16_buf(data);	\
}

#define UFS_U64_HEALTH_DEVICE(name)	\
static u64 sprd_##name##_show(int data)	\
{	\
	return  get_sprd_u64_buf(data);	\
}

UFS_HEALTH_DEVICE(factory_bad_block);
UFS_HEALTH_DEVICE(reserved_block_num_slc_tlc);
UFS_HEALTH_DEVICE(read_reclaim_slc);
UFS_HEALTH_DEVICE(read_reclaim_tlc);
UFS_HEALTH_DEVICE(sudden_power_off_recovery_success);
UFS_HEALTH_DEVICE(min_ec_num_slc);
UFS_HEALTH_DEVICE(max_ec_num_slc);
UFS_HEALTH_DEVICE(ave_ec_num_slc);
UFS_HEALTH_DEVICE(min_ec_num_tlc);
UFS_HEALTH_DEVICE(max_ec_num_tlc);
UFS_HEALTH_DEVICE(ave_ec_num_tlc);
UFS_HEALTH_DEVICE(cumulative_host_read);
UFS_HEALTH_DEVICE(cumulative_host_write);
UFS_HEALTH_DEVICE(initialization_count);
UFS_HEALTH_DEVICE(waf_total);
UFS_HEALTH_DEVICE(rtbb_esf);
UFS_HEALTH_DEVICE(rtbb_psf);
UFS_HEALTH_DEVICE(ffu_success_cnt);
UFS_HEALTH_DEVICE(ffu_fail_cnt);
UFS_HEALTH_DEVICE(spare_block_count);
UFS_HEALTH_DEVICE(lvd_count);
UFS_HEALTH_DEVICE(pre_eol_warning_level);
UFS_HEALTH_DEVICE(uecc_count);
UFS_HEALTH_DEVICE(current_controller_temperature_dac);
UFS_HEALTH_DEVICE(current_temp_nand_ce0);
UFS_HEALTH_DEVICE(current_temp_nand_ce1);
UFS_HEALTH_DEVICE(current_temp_nand_ce2);
UFS_HEALTH_DEVICE(current_temp_nand_ce3);
UFS_HEALTH_DEVICE(current_temp_nand_ce4);
UFS_HEALTH_DEVICE(current_temp_nand_ce5);
UFS_HEALTH_DEVICE(current_temp_nand_ce6);
UFS_HEALTH_DEVICE(current_temp_nand_ce7);
UFS_HEALTH_DEVICE(min_nand_temp_dac);
UFS_HEALTH_DEVICE(max_nand_temp_dac);
UFS_HEALTH_DEVICE(temperature_below_negative_25c);
UFS_HEALTH_DEVICE(ctrl_temp_in_range_100c_to_110c);
UFS_HEALTH_DEVICE(ctrl_temp_in_range_110c_to_120c);
UFS_HEALTH_DEVICE(sram_fail_count);
UFS_HEALTH_DEVICE(rtbb_count);
UFS_HEALTH_DEVICE(metadata_corruption_flag);
UFS_HEALTH_DEVICE(hid_enable_cnt);
UFS_HEALTH_DEVICE(device_dirty_status);
UFS_HEALTH_DEVICE(ec_percentile_values);
UFS_HEALTH_DEVICE(sudden_power_off_count);
UFS_HEALTH_DEVICE(health_data);
//SAMSUNG health data
UFS_HEALTH_DEVICE(length_of_descriptor);
UFS_SAMSUNG_HEALTH_DEVICE(descriptor_type);
UFS_SAMSUNG_HEALTH_DEVICE(ssr_version);
UFS_HEALTH_DEVICE(maximum_slc_erase_cycle);
UFS_HEALTH_DEVICE(minimum_slc_erase_cycle);
UFS_HEALTH_DEVICE(average_slc_erase_cycle);
UFS_HEALTH_DEVICE(maximum_mlc_erase_cycle);
UFS_HEALTH_DEVICE(minimum_mlc_erase_cycle);
UFS_HEALTH_DEVICE(average_mlc_erase_cycle);
UFS_HEALTH_DEVICE(read_reclaim_count);
UFS_HEALTH_DEVICE(initial_bad_block);
UFS_HEALTH_DEVICE(run_time_bad_block);
UFS_HEALTH_DEVICE(remain_reserved_block);
UFS_HEALTH_DEVICE(written_data);
UFS_HEALTH_DEVICE(open_count);
UFS_HEALTH_DEVICE(firmware_success_count);
UFS_HEALTH_DEVICE(read_data);
UFS_HEALTH_DEVICE(pon_and_initial_count);
UFS_HEALTH_DEVICE(spor_and_inital_count);
UFS_HEALTH_DEVICE(bad_block_marked_by_read_fail);
UFS_HEALTH_DEVICE(bad_block_marked_by_program_fail);
UFS_HEALTH_DEVICE(bad_block_marked_by_erase_fail);
//SKHYNIX health data
UFS_U16_HEALTH_DEVICE(wFactoryBadBlockCount);
UFS_U16_HEALTH_DEVICE(wRuntimeBadBlockCount);
UFS_U16_HEALTH_DEVICE(wMaxBlockEraseCount);
UFS_U16_HEALTH_DEVICE(wMinBlockEraseCount);
UFS_U16_HEALTH_DEVICE(wAveBlockEraseCount);
UFS_U16_HEALTH_DEVICE(wReadReclaimCount);
UFS_HEALTH_DEVICE(dSPOCount);
UFS_HEALTH_DEVICE(dTotalWriteSize100M);
UFS_HEALTH_DEVICE(dLVDcount);
UFS_U16_HEALTH_DEVICE(wFFUCount);
UFS_HEALTH_DEVICE(dTotalReadSize100M);
UFS_SAMSUNG_HEALTH_DEVICE(bRemainReservedBlockCount);
UFS_U16_HEALTH_DEVICE(wReadBadBlockCount);
UFS_U16_HEALTH_DEVICE(wPGMBadBlockCount);
UFS_U16_HEALTH_DEVICE(wEraseBadBlockCount);
UFS_SAMSUNG_HEALTH_DEVICE(bSRAM_FC_1);
UFS_SAMSUNG_HEALTH_DEVICE(bSRAM_FC_2);
UFS_SAMSUNG_HEALTH_DEVICE(bSRAM_FC_3);
UFS_HEALTH_DEVICE(dInitialCount);
UFS_HEALTH_DEVICE(dOVDCount);
UFS_SAMSUNG_HEALTH_DEVICE(bDeviceLifeTimeEstA_1PC);
UFS_HEALTH_DEVICE(dMaxSLCEraseCount);
UFS_HEALTH_DEVICE(dMinSLCEraseCount);
UFS_HEALTH_DEVICE(dAveSLCEraseCount);
UFS_HEALTH_DEVICE(dTooHighTempCount);
UFS_HEALTH_DEVICE(dTooLowTempCount);
UFS_HEALTH_DEVICE(dTotalECCCount);
UFS_SAMSUNG_HEALTH_DEVICE(bCCDResult);
UFS_U64_HEALTH_DEVICE(ullCumulativeWrittenSize10MB_WB);
UFS_U64_HEALTH_DEVICE(ullCumulativeWrittenSize10MB_NM);
UFS_HEALTH_DEVICE(dwTestReadTriggerReadReclaimCount);
UFS_HEALTH_DEVICE(dwNormalReadTriggerReadReclaimCount);
UFS_HEALTH_DEVICE(dwUFSActiveTime);

int ufs_get_health_report(struct ufs_hba *hba)
{
	struct ufs_sprd_host *host = ufshcd_get_variant(hba);
	struct scsi_device *sdp;
	unsigned long flags;
	int ret;
	struct scsi_sense_hdr sshdr;
	uint8_t *read_buffer_data;
	unsigned char write_buffer_data[WRITE_BUFFER_LEN] = {0};
	unsigned char cmd0[10] = {0};
	unsigned char cmd1[10] = {0};
	unsigned char cmd2[16] = {0}; // set password
	unsigned char cmd3[16] = {0}; // enter vendor mode
	unsigned char cmd4[16] = {0}; // read ssr
	unsigned char cmd5[16] = {0}; // exit vendor mode
	unsigned char cmd_ymtc[16] = {0};
	unsigned char cmd_skhynix[16] = {0};

	spin_lock_irqsave(hba->host->host_lock, flags);
	sdp = host->sdev_ufs_lu[0];
	if (sdp) {
		ret = scsi_device_get(sdp);
		if (!ret && !scsi_device_online(sdp)) {
			ret = -ENODEV;
			scsi_device_put(sdp);
		}
	} else {
		ret = -ENODEV;
	}
	spin_unlock_irqrestore(hba->host->host_lock, flags);

	if (ret)
		return ret;

	read_buffer_data = kzalloc(READ_BUFFER_LEN, GFP_KERNEL);
	if (!read_buffer_data) {
		scsi_device_put(sdp);
		return -ENOMEM;
	}

	if (hba->dev_info.wmanufacturerid == UFS_VENDOR_YMTC) {
		/*
		 * UC260/B5TH: READ_BUFFER only per YMTC app note.
		 * UPIU: 4KB data segment + 16-byte command slot (CDB + 0x02 0x00 ext).
		 * Health report payload is 512 bytes (CDB alloc length 0x200).
		 */
		cmd_ymtc[0] = READ_BUFFER;
		cmd_ymtc[1] = 0xC1;
		cmd_ymtc[6] = 0x00;
		cmd_ymtc[7] = 0x02;
		cmd_ymtc[8] = 0x00;
		cmd_ymtc[10] = 0x02;
		cmd_ymtc[11] = 0x00;

		ret = vendor_scsi_execute_custom(sdp, cmd_ymtc, DMA_FROM_DEVICE,
						 read_buffer_data, READ_YMTC_BUFFER_LEN,
						 NULL, &sshdr,
						 msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
		if (ret) {
			sdev_printk(KERN_WARNING, sdp,
				    "READ_BUFFER fail, ret=%d, sense=%x/%x/%x\n",
				    ret, sshdr.sense_key, sshdr.asc, sshdr.ascq);
			goto out;
		}

		get_ufshealth_data(read_buffer_data, READ_YMTC_BUFFER_LEN);
	}

	if (hba->dev_info.wmanufacturerid == UFS_VENDOR_XBSTOR) {
		write_buffer_data[0] = 0xBB;
		write_buffer_data[1] = 0x40;
		write_buffer_data[2] = 0x10;

		cmd0[0] = WRITE_BUFFER;	/* 0x3B: WRITE_BUFFER */
		cmd0[1] = 0xE1;			/* MODE */
		cmd0[2] = 0x0;
		cmd0[3] = 0x0;
		cmd0[4] = 0x0;
		cmd0[5] = 0x0;
		cmd0[6] = 0x0;
		cmd0[7] = 0x0;
		cmd0[8] = 0x2c;			/* PARAMETER LIST LENGTH  */
		cmd0[9] = 0x0;

		ret = scsi_execute(sdp, cmd0, DMA_TO_DEVICE,
					write_buffer_data, WRITE_BUFFER_LEN, NULL, &sshdr,
					msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
		if (ret) {
			sdev_printk(KERN_WARNING, sdp, "WRITE_BUFFER fail.\n");
			goto out;
		}

		cmd1[0] = READ_BUFFER;
		cmd1[1] = 0xC1;
		cmd1[2] = 0x0;
		cmd1[3] = 0x0;
		cmd1[4] = 0x0;
		cmd1[5] = 0x0;
		cmd1[6] = 0x0;
		cmd1[7] = 0x10;
		cmd1[8] = 0x0;
		cmd1[9] = 0x0;

		ret = scsi_execute(sdp, cmd1, DMA_FROM_DEVICE,
					read_buffer_data, READ_BUFFER_LEN, NULL, &sshdr,
					msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
		if (ret) {
			sdev_printk(KERN_WARNING, sdp, "READ_BUFFER fail.\n");
			goto out;
		}

		get_ufshealth_data(read_buffer_data, 0x1000);
	}

	if (hba->dev_info.wmanufacturerid == UFS_VENDOR_SAMSUNG) {
		cmd2[0] = 0xC0; /* SET PASSWORD */
		cmd2[1] = 0x03; /* MODE */
		cmd2[2] = 0x76;
		cmd2[3] = 0x7E;
		cmd2[4] = 0xD0;
		cmd2[5] = 0x3A;
		cmd2[6] = 0x0;
		cmd2[7] = 0x0;
		cmd2[8] = 0x0;  /* PARAMETER LIST LENGTH  */
		cmd2[9] = 0x0;
		cmd2[10] = 0x0;
		cmd2[11] = 0x0;
		cmd2[12] = 0x0;
		cmd2[13] = 0x0;
		cmd2[14] = 0x0;
		cmd2[15] = 0x0;

		cmd3[0] = 0xC0; /* ENTER VENDOR MODE */
		cmd3[1] = 0x00;
		cmd3[2] = 0x5C;
		cmd3[3] = 0x38;
		cmd3[4] = 0x23;
		cmd3[5] = 0xAE;
		cmd3[6] = 0x76;
		cmd3[7] = 0x7E;
		cmd3[8] = 0xD0;
		cmd3[9] = 0x3A;
		cmd3[10] = 0x0;
		cmd3[11] = 0x0;
		cmd3[12] = 0x0;
		cmd3[13] = 0x0;
		cmd3[14] = 0x0;
		cmd3[15] = 0x0;
		ret = vendor_scsi_execute_custom(sdp, cmd3, DMA_NONE,
					NULL, 0, NULL, &sshdr,
					msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
		if (ret) {
			ret = vendor_scsi_execute_custom(sdp, cmd2, DMA_NONE,
						NULL, 0, NULL, &sshdr,
						msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
			if(ret){
				sdev_printk(KERN_WARNING, sdp, "set_password fail ret= %x.\n",ret);
				goto out;
			}
			ret = vendor_scsi_execute_custom(sdp, cmd3, DMA_NONE,
					NULL, 0, NULL, &sshdr,
					msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
			if (ret) {
				sdev_printk(KERN_WARNING, sdp, "set_enter_mode C0 00 fail ret= %x.\n",ret);
				goto out;
			}
		}

		cmd4[0] = 0xC0; /* read ssr*/
		cmd4[1] = 0x40;
		cmd4[2] = 0x00;
		cmd4[3] = 0x00;
		cmd4[4] = 0x01;
		cmd4[5] = 0x0A;
		cmd4[6] = 0x00;
		cmd4[7] = 0x00;
		cmd4[8] = 0x00;
		cmd4[9] = 0x00;
		cmd4[10] = 0x00;
		cmd4[11] = 0x00;
		cmd4[12] = 0x00;
		cmd4[13] = 0x00;
		cmd4[14] = 0x02;
		cmd4[15] = 0x00;
		ret = vendor_scsi_execute_custom(sdp, cmd4, DMA_FROM_DEVICE,
					read_buffer_data, READ_SAMSUNG_BUFFER_LEN, NULL, &sshdr,
					msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
		if (ret) {
			sdev_printk(KERN_WARNING, sdp, "set_read fail ret= %x.\n",ret);
			goto out;
		}
		get_ufshealth_data(read_buffer_data, READ_SAMSUNG_BUFFER_LEN);
		cmd5[0] = 0xC0; /* EXIT */
		cmd5[1] = 0x01;
		cmd5[2] = 0x0;
		cmd5[3] = 0x0;
		cmd5[4] = 0x0;
		cmd5[5] = 0x0;
		cmd5[6] = 0x0;
		cmd5[7] = 0x0;
		cmd5[8] = 0x0;
		cmd5[9] = 0x0;
		cmd5[10] = 0x0;
		cmd5[11] = 0x0;
		cmd5[12] = 0x0;
		cmd5[13] = 0x0;
		cmd5[14] = 0x0;
		cmd5[15] = 0x0;
		ret = vendor_scsi_execute_custom(sdp, cmd5, DMA_NONE,
							NULL, 0, NULL, &sshdr,
							msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
		if (ret) {
			sdev_printk(KERN_WARNING, sdp, "set_exit C0 01 fail ret= %x.\n",ret);
		}
	}
	if (hba->dev_info.wmanufacturerid == UFS_VENDOR_SKHYNIX ) {
		cmd_skhynix[0] = 0xD0;
		cmd_skhynix[1] = 0x0F;
		cmd_skhynix[2] = 0x53;
		cmd_skhynix[3] = 0x00;
		cmd_skhynix[10] = 0x00;
		cmd_skhynix[11] = 0x6E;
		cmd_skhynix[12] = 0x00;

		ret = vendor_scsi_execute_custom(sdp, cmd_skhynix, DMA_FROM_DEVICE,
					read_buffer_data, READ_SKHYNIX_BUFFER_LEN, NULL, &sshdr,
					msecs_to_jiffies(1000), 3, 0, RQF_PM, NULL);
		if (ret) {
			sdev_printk(KERN_WARNING, sdp,
				    "READ_BUFFER fail, ret=%d, sense=%x/%x/%x\n",
				    ret, sshdr.sense_key, sshdr.asc, sshdr.ascq);
			goto out;
		}

		get_ufshealth_data(read_buffer_data, READ_SKHYNIX_BUFFER_LEN);
	}

out:
	scsi_device_put(sdp);
	kfree(read_buffer_data);
	return ret;
}

static ssize_t factory_bad_block_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_factory_bad_block_show(0);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t reserved_block_num_slc_tlc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_reserved_block_num_slc_tlc_show(4);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t rtbb_esf_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_rtbb_esf_show(156);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t rtbb_psf_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_rtbb_psf_show(152);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t uecc_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err = -1;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_uecc_count_show(80);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t read_reclaim_slc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_read_reclaim_slc_show(8);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t read_reclaim_tlc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_read_reclaim_tlc_show(12);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_controller_temperature_dac_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_controller_temperature_dac_show(84);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t sudden_power_off_recovery_success_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_sudden_power_off_recovery_success_show(72);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t min_ec_num_slc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_min_ec_num_slc_show(16);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t max_ec_num_slc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_max_ec_num_slc_show(20);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ave_ec_num_slc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ave_ec_num_slc_show(24);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t min_ec_num_tlc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_min_ec_num_tlc_show(28);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t max_ec_num_tlc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_max_ec_num_tlc_show(32);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ave_ec_num_tlc_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ave_ec_num_tlc_show(36);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t cumulative_host_read_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_cumulative_host_read_show(44);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t cumulative_host_write_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_cumulative_host_write_show(48);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t initialization_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_initialization_count_show(52);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t waf_total_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_waf_total_show(148);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ffu_success_cnt_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ffu_success_cnt_show(56);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ffu_fail_cnt_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ffu_fail_cnt_show(172);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t spare_block_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_spare_block_count_show(68);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t health_data_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	int err;
	u32 data;
	int i;
	int count = 0;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	count += snprintf(buf + count, PAGE_SIZE,
			"All health report(4 byte size):\n");
	for (i = 0; i < 1000; i = i + 4) {
		data = sprd_health_data_show(i);
		count += snprintf(buf + count, PAGE_SIZE, "%08x ", data);
	}
	count += snprintf(buf + count, PAGE_SIZE, "\n");

	return count;
}

static ssize_t lvd_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_lvd_count_show(40);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t pre_eol_warning_level_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_pre_eol_warning_level_show(76);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_temp_nand_ce0_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_temp_nand_ce0_show(88);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_temp_nand_ce1_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_temp_nand_ce1_show(92);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_temp_nand_ce2_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_temp_nand_ce2_show(96);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_temp_nand_ce3_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_temp_nand_ce3_show(100);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_temp_nand_ce4_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_temp_nand_ce4_show(104);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_temp_nand_ce5_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_temp_nand_ce5_show(108);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_temp_nand_ce6_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_temp_nand_ce6_show(112);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t current_temp_nand_ce7_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_current_temp_nand_ce7_show(116);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t min_nand_temp_dac_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_min_nand_temp_dac_show(120);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t max_nand_temp_dac_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_max_nand_temp_dac_show(124);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t temperature_below_negative_25c_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_temperature_below_negative_25c_show(128);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ctrl_temp_in_range_100c_to_110c_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ctrl_temp_in_range_100c_to_110c_show(132);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ctrl_temp_in_range_110c_to_120c_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ctrl_temp_in_range_110c_to_120c_show(136);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}
static ssize_t sram_fail_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_sram_fail_count_show(140);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t rtbb_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_rtbb_count_show(164);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t metadata_corruption_flag_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_metadata_corruption_flag_show(192);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t hid_enable_cnt_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_hid_enable_cnt_show(200);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t device_dirty_status_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_device_dirty_status_show(204);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ec_percentile_values_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ec_percentile_values_show(232);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t sudden_power_off_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_sudden_power_off_count_show(268);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t length_of_descriptor_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_length_of_descriptor_show(0);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t descriptor_type_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_descriptor_type_show(4);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ssr_version_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ssr_version_show(5);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t maximum_slc_erase_cycle_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_maximum_slc_erase_cycle_show(8);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t minimum_slc_erase_cycle_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_minimum_slc_erase_cycle_show(12);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t average_slc_erase_cycle_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_average_slc_erase_cycle_show(16);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t maximum_mlc_erase_cycle_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_maximum_mlc_erase_cycle_show(20);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t minimum_mlc_erase_cycle_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_minimum_mlc_erase_cycle_show(24);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t average_mlc_erase_cycle_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_average_mlc_erase_cycle_show(28);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t read_reclaim_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_read_reclaim_count_show(32);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t initial_bad_block_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_initial_bad_block_show(36);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t run_time_bad_block_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_run_time_bad_block_show(40);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t remain_reserved_block_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_remain_reserved_block_show(44);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t written_data_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_written_data_show(56);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t open_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_open_count_show(60);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t firmware_success_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_firmware_success_count_show(64);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t read_data_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_read_data_show(68);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t pon_and_initial_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_pon_and_initial_count_show(76);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t spor_and_inital_count_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_spor_and_inital_count_show(80);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bad_block_marked_by_read_fail_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bad_block_marked_by_read_fail_show(88);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bad_block_marked_by_program_fail_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bad_block_marked_by_program_fail_show(92);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bad_block_marked_by_erase_fail_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bad_block_marked_by_erase_fail_show(96);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wFactoryBadBlockCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wFactoryBadBlockCount_show(0);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wRuntimeBadBlockCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wRuntimeBadBlockCount_show(2);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wMaxBlockEraseCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wMaxBlockEraseCount_show(4);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wMinBlockEraseCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wMinBlockEraseCount_show(6);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wAveBlockEraseCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wAveBlockEraseCount_show(8);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wReadReclaimCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wReadReclaimCount_show(10);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dSPOCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dSPOCount_show(12);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dTotalWriteSize100M_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dTotalWriteSize100M_show(16);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dLVDcount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dLVDcount_show(20);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wFFUCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wFFUCount_show(24);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dTotalReadSize100M_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dTotalReadSize100M_show(26);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bRemainReservedBlockCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bRemainReservedBlockCount_show(30);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wReadBadBlockCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wReadBadBlockCount_show(31);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}


static ssize_t wPGMBadBlockCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wPGMBadBlockCount_show(33);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t wEraseBadBlockCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u16 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_wEraseBadBlockCount_show(35);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bSRAM_FC_1_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bSRAM_FC_1_show(37);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bSRAM_FC_2_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bSRAM_FC_2_show(38);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bSRAM_FC_3_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bSRAM_FC_3_show(39);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dInitialCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dInitialCount_show(39);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dOVDCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dOVDCount_show(44);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bDeviceLifeTimeEstA_1PC_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bDeviceLifeTimeEstA_1PC_show(48);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dMaxSLCEraseCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dMaxSLCEraseCount_show(57);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dMinSLCEraseCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dMinSLCEraseCount_show(61);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dAveSLCEraseCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dAveSLCEraseCount_show(65);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dTooHighTempCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dTooHighTempCount_show(69);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dTooLowTempCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dTooLowTempCount_show(73);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dTotalECCCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dTotalECCCount_show(77);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t bCCDResult_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u8 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_bCCDResult_show(81);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t ullCumulativeWrittenSize10MB_WB_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u64 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ullCumulativeWrittenSize10MB_WB_show(82);
	return snprintf(buf, PAGE_SIZE, "0x%llx\n", data);
}

static ssize_t ullCumulativeWrittenSize10MB_NM_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u64 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_ullCumulativeWrittenSize10MB_NM_show(90);
	return snprintf(buf, PAGE_SIZE, "0x%llx\n", data);
}

static ssize_t dwTestReadTriggerReadReclaimCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dwTestReadTriggerReadReclaimCount_show(98);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dwNormalReadTriggerReadReclaimCount_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dwNormalReadTriggerReadReclaimCount_show(102);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static ssize_t dwUFSActiveTime_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	u32 data = 0;
	int err;

	err = ufs_get_health_report(hba);
	if (err) {
		dev_err(hba->dev, "%s: Failed getting ufs health report. err = %d.\n",
			__func__, err);
		return err;
	}

	data = sprd_dwUFSActiveTime_show(106);
	return snprintf(buf, PAGE_SIZE, "0x%x\n", data);
}

static DEVICE_ATTR_RO(factory_bad_block);
static DEVICE_ATTR_RO(reserved_block_num_slc_tlc);
static DEVICE_ATTR_RO(read_reclaim_slc);
static DEVICE_ATTR_RO(read_reclaim_tlc);
static DEVICE_ATTR_RO(min_ec_num_slc);
static DEVICE_ATTR_RO(max_ec_num_slc);
static DEVICE_ATTR_RO(ave_ec_num_slc);
static DEVICE_ATTR_RO(min_ec_num_tlc);
static DEVICE_ATTR_RO(max_ec_num_tlc);
static DEVICE_ATTR_RO(ave_ec_num_tlc);
static DEVICE_ATTR_RO(lvd_count);
static DEVICE_ATTR_RO(cumulative_host_read);
static DEVICE_ATTR_RO(cumulative_host_write);
static DEVICE_ATTR_RO(initialization_count);
static DEVICE_ATTR_RO(ffu_success_cnt);
static DEVICE_ATTR_RO(spare_block_count);
static DEVICE_ATTR_RO(sudden_power_off_recovery_success);
static DEVICE_ATTR_RO(pre_eol_warning_level);
static DEVICE_ATTR_RO(uecc_count);
static DEVICE_ATTR_RO(current_controller_temperature_dac);
static DEVICE_ATTR_RO(current_temp_nand_ce0);
static DEVICE_ATTR_RO(current_temp_nand_ce1);
static DEVICE_ATTR_RO(current_temp_nand_ce2);
static DEVICE_ATTR_RO(current_temp_nand_ce3);
static DEVICE_ATTR_RO(current_temp_nand_ce4);
static DEVICE_ATTR_RO(current_temp_nand_ce5);
static DEVICE_ATTR_RO(current_temp_nand_ce6);
static DEVICE_ATTR_RO(current_temp_nand_ce7);
static DEVICE_ATTR_RO(min_nand_temp_dac);
static DEVICE_ATTR_RO(max_nand_temp_dac);
static DEVICE_ATTR_RO(temperature_below_negative_25c);
static DEVICE_ATTR_RO(ctrl_temp_in_range_100c_to_110c);
static DEVICE_ATTR_RO(ctrl_temp_in_range_110c_to_120c);
static DEVICE_ATTR_RO(sram_fail_count);
static DEVICE_ATTR_RO(waf_total);
static DEVICE_ATTR_RO(rtbb_psf);
static DEVICE_ATTR_RO(rtbb_esf);
static DEVICE_ATTR_RO(rtbb_count);
static DEVICE_ATTR_RO(ffu_fail_cnt);
static DEVICE_ATTR_RO(metadata_corruption_flag);
static DEVICE_ATTR_RO(hid_enable_cnt);
static DEVICE_ATTR_RO(device_dirty_status);
static DEVICE_ATTR_RO(ec_percentile_values);
static DEVICE_ATTR_RO(sudden_power_off_count);
static DEVICE_ATTR_RO(health_data);

static struct attribute *ufs_sysfs_health_report[] = {
	&dev_attr_factory_bad_block.attr,
	&dev_attr_reserved_block_num_slc_tlc.attr,
	&dev_attr_read_reclaim_slc.attr,
	&dev_attr_read_reclaim_tlc.attr,
	&dev_attr_min_ec_num_slc.attr,
	&dev_attr_max_ec_num_slc.attr,
	&dev_attr_ave_ec_num_slc.attr,
	&dev_attr_min_ec_num_tlc.attr,
	&dev_attr_max_ec_num_tlc.attr,
	&dev_attr_ave_ec_num_tlc.attr,
	&dev_attr_lvd_count.attr,
	&dev_attr_cumulative_host_read.attr,
	&dev_attr_cumulative_host_write.attr,
	&dev_attr_initialization_count.attr,
	&dev_attr_ffu_success_cnt.attr,
	&dev_attr_spare_block_count.attr,
	&dev_attr_sudden_power_off_recovery_success.attr,
	&dev_attr_pre_eol_warning_level.attr,
	&dev_attr_uecc_count.attr,
	&dev_attr_current_controller_temperature_dac.attr,
	&dev_attr_current_temp_nand_ce0.attr,
	&dev_attr_current_temp_nand_ce1.attr,
	&dev_attr_current_temp_nand_ce2.attr,
	&dev_attr_current_temp_nand_ce3.attr,
	&dev_attr_current_temp_nand_ce4.attr,
	&dev_attr_current_temp_nand_ce5.attr,
	&dev_attr_current_temp_nand_ce6.attr,
	&dev_attr_current_temp_nand_ce7.attr,
	&dev_attr_min_nand_temp_dac.attr,
	&dev_attr_max_nand_temp_dac.attr,
	&dev_attr_temperature_below_negative_25c.attr,
	&dev_attr_ctrl_temp_in_range_100c_to_110c.attr,
	&dev_attr_ctrl_temp_in_range_110c_to_120c.attr,
	&dev_attr_sram_fail_count.attr,
	&dev_attr_waf_total.attr,
	&dev_attr_rtbb_esf.attr,
	&dev_attr_rtbb_psf.attr,
	&dev_attr_rtbb_count.attr,
	&dev_attr_ffu_fail_cnt.attr,
	&dev_attr_metadata_corruption_flag.attr,
	&dev_attr_hid_enable_cnt.attr,
	&dev_attr_device_dirty_status.attr,
	&dev_attr_ec_percentile_values.attr,
	&dev_attr_sudden_power_off_count.attr,
	&dev_attr_health_data.attr,
	NULL,
};

static DEVICE_ATTR_RO(length_of_descriptor);
static DEVICE_ATTR_RO(descriptor_type);
static DEVICE_ATTR_RO(ssr_version);
static DEVICE_ATTR_RO(maximum_slc_erase_cycle);
static DEVICE_ATTR_RO(minimum_slc_erase_cycle);
static DEVICE_ATTR_RO(average_slc_erase_cycle);
static DEVICE_ATTR_RO(maximum_mlc_erase_cycle);
static DEVICE_ATTR_RO(minimum_mlc_erase_cycle);
static DEVICE_ATTR_RO(average_mlc_erase_cycle);
static DEVICE_ATTR_RO(read_reclaim_count);
static DEVICE_ATTR_RO(initial_bad_block);
static DEVICE_ATTR_RO(run_time_bad_block);
static DEVICE_ATTR_RO(remain_reserved_block);
static DEVICE_ATTR_RO(written_data);
static DEVICE_ATTR_RO(open_count);
static DEVICE_ATTR_RO(firmware_success_count);
static DEVICE_ATTR_RO(read_data);
static DEVICE_ATTR_RO(pon_and_initial_count);
static DEVICE_ATTR_RO(spor_and_inital_count);
static DEVICE_ATTR_RO(bad_block_marked_by_read_fail);
static DEVICE_ATTR_RO(bad_block_marked_by_program_fail);
static DEVICE_ATTR_RO(bad_block_marked_by_erase_fail);

static struct attribute *ufs_sysfs_samsung_health_report[] = {
	&dev_attr_length_of_descriptor.attr,
	&dev_attr_descriptor_type.attr,
	&dev_attr_ssr_version.attr,
	&dev_attr_maximum_slc_erase_cycle.attr,
	&dev_attr_minimum_slc_erase_cycle.attr,
	&dev_attr_average_slc_erase_cycle.attr,
	&dev_attr_maximum_mlc_erase_cycle.attr,
	&dev_attr_minimum_mlc_erase_cycle.attr,
	&dev_attr_average_mlc_erase_cycle.attr,
	&dev_attr_read_reclaim_count.attr,
	&dev_attr_initial_bad_block.attr,
	&dev_attr_run_time_bad_block.attr,
	&dev_attr_remain_reserved_block.attr,
	&dev_attr_written_data.attr,
	&dev_attr_open_count.attr,
	&dev_attr_firmware_success_count.attr,
	&dev_attr_read_data.attr,
	&dev_attr_pon_and_initial_count.attr,
	&dev_attr_spor_and_inital_count.attr,
	&dev_attr_bad_block_marked_by_read_fail.attr,
	&dev_attr_bad_block_marked_by_program_fail.attr,
	&dev_attr_bad_block_marked_by_erase_fail.attr,
	&dev_attr_health_data.attr,
	NULL,
};

static DEVICE_ATTR_RO(wFactoryBadBlockCount);
static DEVICE_ATTR_RO(wRuntimeBadBlockCount);
static DEVICE_ATTR_RO(wMaxBlockEraseCount);
static DEVICE_ATTR_RO(wMinBlockEraseCount);
static DEVICE_ATTR_RO(wAveBlockEraseCount);
static DEVICE_ATTR_RO(wReadReclaimCount);
static DEVICE_ATTR_RO(dSPOCount);
static DEVICE_ATTR_RO(dTotalWriteSize100M);
static DEVICE_ATTR_RO(dLVDcount);
static DEVICE_ATTR_RO(wFFUCount);
static DEVICE_ATTR_RO(dTotalReadSize100M);
static DEVICE_ATTR_RO(bRemainReservedBlockCount);
static DEVICE_ATTR_RO(wReadBadBlockCount);
static DEVICE_ATTR_RO(wPGMBadBlockCount);
static DEVICE_ATTR_RO(wEraseBadBlockCount);
static DEVICE_ATTR_RO(bSRAM_FC_1);
static DEVICE_ATTR_RO(bSRAM_FC_2);
static DEVICE_ATTR_RO(bSRAM_FC_3);
static DEVICE_ATTR_RO(dInitialCount);
static DEVICE_ATTR_RO(dOVDCount);
static DEVICE_ATTR_RO(bDeviceLifeTimeEstA_1PC);
static DEVICE_ATTR_RO(dMaxSLCEraseCount);
static DEVICE_ATTR_RO(dMinSLCEraseCount);
static DEVICE_ATTR_RO(dAveSLCEraseCount);
static DEVICE_ATTR_RO(dTooHighTempCount);
static DEVICE_ATTR_RO(dTooLowTempCount);
static DEVICE_ATTR_RO(dTotalECCCount);
static DEVICE_ATTR_RO(bCCDResult);
static DEVICE_ATTR_RO(ullCumulativeWrittenSize10MB_WB);
static DEVICE_ATTR_RO(ullCumulativeWrittenSize10MB_NM);
static DEVICE_ATTR_RO(dwTestReadTriggerReadReclaimCount);
static DEVICE_ATTR_RO(dwNormalReadTriggerReadReclaimCount);
static DEVICE_ATTR_RO(dwUFSActiveTime);


static struct attribute *ufs_sysfs_skhynix_health_report[] = {
	&dev_attr_wFactoryBadBlockCount.attr,
	&dev_attr_wRuntimeBadBlockCount.attr,
	&dev_attr_wMaxBlockEraseCount.attr,
	&dev_attr_wMinBlockEraseCount.attr,
	&dev_attr_wAveBlockEraseCount.attr,
	&dev_attr_wReadReclaimCount.attr,
	&dev_attr_dSPOCount.attr,
	&dev_attr_dTotalWriteSize100M.attr,
	&dev_attr_dLVDcount.attr,
	&dev_attr_wFFUCount.attr,
	&dev_attr_dTotalReadSize100M.attr,
	&dev_attr_bRemainReservedBlockCount.attr,
	&dev_attr_remain_reserved_block.attr,
	&dev_attr_wReadBadBlockCount.attr,
	&dev_attr_wPGMBadBlockCount.attr,
	&dev_attr_wEraseBadBlockCount.attr,
	&dev_attr_bSRAM_FC_1.attr,
	&dev_attr_bSRAM_FC_2.attr,
	&dev_attr_bSRAM_FC_3.attr,
	&dev_attr_dInitialCount.attr,
	&dev_attr_dOVDCount.attr,
	&dev_attr_bDeviceLifeTimeEstA_1PC.attr,
	&dev_attr_dMaxSLCEraseCount.attr,
	&dev_attr_dMinSLCEraseCount.attr,
	&dev_attr_dAveSLCEraseCount.attr,
	&dev_attr_dTooHighTempCount.attr,
	&dev_attr_dTooLowTempCount.attr,
	&dev_attr_dTotalECCCount.attr,
	&dev_attr_bCCDResult.attr,
	&dev_attr_ullCumulativeWrittenSize10MB_WB.attr,
	&dev_attr_ullCumulativeWrittenSize10MB_NM.attr,
	&dev_attr_dwTestReadTriggerReadReclaimCount.attr,
	&dev_attr_dwNormalReadTriggerReadReclaimCount.attr,
	&dev_attr_dwUFSActiveTime.attr,
	&dev_attr_health_data.attr,
	NULL,
};

static const struct attribute_group ufs_sysfs_health_report_group = {
	.name = "health_report",
	.attrs = ufs_sysfs_health_report,
};

static const struct attribute_group *ufs_sysfs_health_device_group[] = {
	&ufs_sysfs_health_report_group,
	NULL,
};

static const struct attribute_group ufs_sysfs_samsung_health_report_group = {
	.name = "health_report",
	.attrs = ufs_sysfs_samsung_health_report,
};

static const struct attribute_group *ufs_sysfs_samsung_health_device_group[] = {
	&ufs_sysfs_samsung_health_report_group,
	NULL,
};

static const struct attribute_group ufs_sysfs_skhynix_health_report_group = {
	.name = "health_report",
	.attrs = ufs_sysfs_skhynix_health_report,
};

static const struct attribute_group *ufs_sysfs_skhynix_health_device_group[] = {
	&ufs_sysfs_skhynix_health_report_group,
	NULL,
};

void ufs_sprd_sysfs_add_health_device_nodes(struct ufs_hba *hba)
{
	int ret;

	if (hba->dev_info.wmanufacturerid == UFS_VENDOR_YMTC || hba->dev_info.wmanufacturerid == UFS_VENDOR_XBSTOR) {
		ret = sysfs_create_groups(&hba->dev->kobj, ufs_sysfs_health_device_group);
		if (ret)
			dev_err(hba->dev, "%s: sprd sysfs health device groups creation failed(err = %d)\n",
				__func__, ret);
	} else if (hba->dev_info.wmanufacturerid == UFS_VENDOR_SAMSUNG) {
			ret = sysfs_create_groups(&hba->dev->kobj, ufs_sysfs_samsung_health_device_group);
			if (ret)
				dev_err(hba->dev, "%s: sprd sysfs samsung health device groups creation failed(err = %d)\n",
					__func__, ret);
	} else if (hba->dev_info.wmanufacturerid == UFS_VENDOR_SKHYNIX) {
			ret = sysfs_create_groups(&hba->dev->kobj, ufs_sysfs_skhynix_health_device_group);
			if (ret)
				dev_err(hba->dev, "%s: sprd sysfs skhynix health device groups creation failed(err = %d)\n",
					__func__, ret);
	}
}
EXPORT_SYMBOL_GPL(ufs_sprd_sysfs_add_health_device_nodes);
