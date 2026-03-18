// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/hid.h>
#include <linux/input.h>

#define USB_VENDOR_ID_LEAFLABS        0x1eaf
#define USB_DEVICE_ID_CHANDBREAK      0x0024

#define CHANDBREAK_REPORT_ID          0x14
#define CHANDBREAK_REPORT_SIZE        13

struct chandbreak_drvdata {
	struct input_dev *input;
};

static u16 chandbreak_extract_slider2(const u8 *data)
{
	u64 packed;

	packed = (u64)data[5] |
		 ((u64)data[6] << 8) |
		 ((u64)data[7] << 16) |
		 ((u64)data[8] << 24) |
		 ((u64)data[9] << 32) |
		 ((u64)data[10] << 40) |
		 ((u64)data[11] << 48) |
		 ((u64)data[12] << 56);

	/* buttons[32] + hat[4] + x[10] + y[10] + rx[10] + ry[10] + slider1[10] */
	return (packed >> 54) & 0x3ff;
}

static int chandbreak_raw_event(struct hid_device *hdev,
				struct hid_report *report,
				u8 *data, int size)
{
	struct chandbreak_drvdata *drvdata = hid_get_drvdata(hdev);
	struct input_dev *input;
	u16 slider2;
	int button;

	if (!drvdata || !drvdata->input)
		return 0;

	if (size < CHANDBREAK_REPORT_SIZE)
		return 0;

	if (data[0] != CHANDBREAK_REPORT_ID)
		return 0;

	input = drvdata->input;
	button = !!(data[1] & 0x01);
	slider2 = chandbreak_extract_slider2(data);

	input_report_key(input, BTN_TRIGGER, button);
	input_report_abs(input, ABS_RZ, slider2);
	input_sync(input);

	return 1;
}

static int chandbreak_probe(struct hid_device *hdev,
			    const struct hid_device_id *id)
{
	struct chandbreak_drvdata *drvdata;
	struct input_dev *input;
	int ret;

	drvdata = devm_kzalloc(&hdev->dev, sizeof(*drvdata), GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	input = input_allocate_device();
	if (!input)
		return -ENOMEM;

	input->name = "hid-chandbreak";
	input->phys = hdev->phys;
	input->id.bustype = hdev->bus;
	input->id.vendor  = hdev->vendor;
	input->id.product = hdev->product;
	input->id.version = hdev->version;

	input_set_capability(input, EV_KEY, BTN_TRIGGER);
	input_set_abs_params(input, ABS_RZ, 0, 1023, 0, 0);

	ret = hid_parse(hdev);
	if (ret) {
		hid_err(hdev, "hid_parse failed: %d\n", ret);
		input_free_device(input);
		return ret;
	}

	/* expose hidraw, but skip generic hid-input mapping to avoid duplicates */
	ret = hid_hw_start(hdev, HID_CONNECT_HIDRAW);
	if (ret) {
		hid_err(hdev, "hid_hw_start failed: %d\n", ret);
		input_free_device(input);
		return ret;
	}

	/* ensure the transport is opened even though we bypass hid-input */
	ret = hid_hw_open(hdev);
	if (ret) {
		hid_err(hdev, "hid_hw_open failed: %d\n", ret);
		hid_hw_stop(hdev);
		input_free_device(input);
		return ret;
	}

	/*
	 * Register the input device only after HID is fully up.  Until
	 * hid_set_drvdata() is called below, raw_event() sees drvdata==NULL
	 * and returns 0, so any events arriving in this window are silently
	 * dropped — which is fine during initialisation.
	 */
	ret = input_register_device(input);
	if (ret) {
		hid_err(hdev, "input_register_device failed: %d\n", ret);
		hid_hw_close(hdev);
		hid_hw_stop(hdev);
		input_free_device(input);
		return ret;
	}

	drvdata->input = input;
	hid_set_drvdata(hdev, drvdata);

	hid_info(hdev, "hid-chandbreak attached\n");
	return 0;
}

static void chandbreak_remove(struct hid_device *hdev)
{
	struct chandbreak_drvdata *drvdata = hid_get_drvdata(hdev);

	if (drvdata && drvdata->input)
		input_unregister_device(drvdata->input);
	hid_hw_close(hdev);
	hid_hw_stop(hdev);
}

static const struct hid_device_id chandbreak_devices[] = {
	{ HID_USB_DEVICE(USB_VENDOR_ID_LEAFLABS, USB_DEVICE_ID_CHANDBREAK) },
	{ }
};
MODULE_DEVICE_TABLE(hid, chandbreak_devices);

static struct hid_driver chandbreak_driver = {
	.name       = "hid-chandbreak",
	.id_table   = chandbreak_devices,
	.probe      = chandbreak_probe,
	.remove     = chandbreak_remove,
	.raw_event  = chandbreak_raw_event,
};
module_hid_driver(chandbreak_driver);

MODULE_AUTHOR("AngryNui");
MODULE_DESCRIPTION("HID driver for USB sim handbrake (LeafLabs Maple 1eaf:0024)");
MODULE_LICENSE("GPL");
