/*
This source code base on ilitek_aimv1.c to modify for raydium touch panel 
*/
/*
* This file is free software; you can redistribute it and/or
* modify it under the terms of the GNU  General Public
* License as published by the Free Software Foundation; either
* version 2 of the License, or (at your option) any later version.
*
* This file is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
* General Public License for more details.
*  This is raydium touchscreen driver, there are two method to control the touchpanel 
*  polling and interrupt 
*  on MMP2 SOC dose not support level trigger, on interrupt method has polling INT pint to check 
*  end user has leave touchsreen 
*  you can add .irq item to select polling or interrupt when include the driver 
*
* 2011/03/09
*  version 2.0 
* 2011/03/07
*  first version 1.0 
*/
#include <linux/module.h>
#include <linux/input.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/sched.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/cdev.h>
#include <asm/uaccess.h>

#include <linux/io.h>
#include <linux/gpio.h>
#include <linux/gpio-pxa.h>
#include <linux/delay.h>
#include <mach/mfp-mmp2.h>



#define RAYDIUM_I2C_RETRY_COUNT			3
#define RAYDIUM_I2C_DRIVER_NAME			"raydium_ts"
#define RAYDIUM_FILE_DRIVER_NAME			"RAYDIUM_file"
#define RAYDIUM_DEBUG_LEVEL			KERN_INFO
#define RAYDIUM_ERROR_LEVEL			KERN_ALERT

#define RAYDIUM_TP_CMD_Address	0x02
#define RAYDIUM_TP_CMD_MaxX		0x0A
#define RAYDIUM_TP_CMD_MaxX2		0x0B
#define RAYDIUM_TP_CMD_MaxY		0x0C
#define RAYDIUM_TP_CMD_MaxY2		0x0D
#define RAYDIUM_TP_CMD_TPoints		0x10
#define RAYDIUM_TP_CMD_READ_ADD_DATA		0x11
#define RAYDIUM_TP_CMD_CALIBRATION 0x5D

MODULE_AUTHOR("Luna_Huang");
MODULE_DESCRIPTION("RAYDIUM I2C touch driver for OLPC 1.75 platform");
MODULE_LICENSE("GPL");

static int RAYDIUM_i2c_register_device(void);
static void RAYDIUM_set_input_param(struct input_dev*, int, int, int);
static int RAYDIUM_i2c_read_tp_info(void);
static int RAYDIUM_init(void);
static void RAYDIUM_exit(void);

static int RAYDIUM_i2c_transfer(struct i2c_client*, struct i2c_msg*, int);
static int RAYDIUM_i2c_read(struct i2c_client*, uint8_t, uint8_t*, int);
static int RAYDIUM_i2c_process_and_report(void);
static int RAYDIUM_i2c_suspend(struct i2c_client*, pm_message_t);
static int RAYDIUM_i2c_resume(struct i2c_client*);
static void RAYDIUM_i2c_shutdown(struct i2c_client*);
static int RAYDIUM_i2c_probe(struct i2c_client*, const struct i2c_device_id*);
static int RAYDIUM_i2c_remove(struct i2c_client*);
static int RAYDIUM_i2c_polling_thread(void*);
static irqreturn_t RAYDIUM_i2c_isr(int, void*);
static void RAYDIUM_i2c_irq_work_queue_func(struct work_struct*);

static int get_INT(void); 						//Luna_0302

//Luna_0306 MAX_X and MAX_Y must be correct (get from spec. or vendor) if dose not correct will have on loaction 
#define TS_MIN_X 0
#define TS_MAX_X 896		//touchscreen IC setting must be correct 
#define TS_MIN_Y 0
#define TS_MAX_Y 672		//touchscreen IC setting must be correct 

struct i2c_data {
        struct input_dev *input_dev;
        struct i2c_client *client;
        struct task_struct *thread;
        int max_x;
        int max_y;
	int max_tp;
	int max_btn;
        int x_ch;
        int y_ch;
        int valid_i2c_register;
        int valid_input_register;
	int stop_polling;
	struct semaphore wr_sem;
	int protocol_ver;
	int valid_irq_request;
	struct workqueue_struct *irq_work_queue;
	struct work_struct irq_work;
};

struct dev_data {
        dev_t devno;
        struct cdev cdev;
        struct class *class;
};

static struct i2c_data i2c;
static struct dev_data dev;

static const struct i2c_device_id RAYDIUM_i2c_id[] ={
	{RAYDIUM_I2C_DRIVER_NAME, 0}, {}
};
MODULE_DEVICE_TABLE(i2c, RAYDIUM_i2c_id);

static struct i2c_driver RAYDIUM_i2c_driver = {
	.id_table = RAYDIUM_i2c_id,
	.driver = {.name = RAYDIUM_I2C_DRIVER_NAME},
	.resume = RAYDIUM_i2c_resume,
        .suspend  = RAYDIUM_i2c_suspend,
	.shutdown = RAYDIUM_i2c_shutdown,
	.probe = RAYDIUM_i2c_probe,
	.remove = RAYDIUM_i2c_remove,
};

static void 
RAYDIUM_set_input_param(
	struct input_dev *input, 
	int max_tp, 
	int max_x, 
	int max_y)
{
	input->evbit[0] = BIT_MASK(EV_KEY) | BIT_MASK(EV_ABS);
	input->keybit[BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH);

        input_set_abs_params(input, ABS_X, 0, max_x, 0, 0);
        input_set_abs_params(input, ABS_Y, 0, max_y, 0, 0);

        input_set_abs_params(input, ABS_MT_POSITION_X, 0, max_x, 0, 0);
        input_set_abs_params(input, ABS_MT_POSITION_Y, 0, max_y, 0, 0);
        input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
        input_set_abs_params(input, ABS_MT_WIDTH_MAJOR, 0, 255, 0, 0);
        input_set_abs_params(input, ABS_MT_TRACKING_ID, 0, max_tp, 0, 0);

	input->name = RAYDIUM_I2C_DRIVER_NAME;
	input->id.bustype = BUS_I2C;
	input->dev.parent = &(i2c.client)->dev;
}

static int 
RAYDIUM_i2c_transfer(
	struct i2c_client *client, struct i2c_msg *msgs, int cnt)
{
	int ret, count=RAYDIUM_I2C_RETRY_COUNT;
	while(count >= 0){
		count-= 1;
		ret = down_interruptible(&i2c.wr_sem);    			//enable read semaphore
                ret = i2c_transfer(client->adapter, msgs, cnt);
                up(&i2c.wr_sem);								// release semaphore 
                if(ret < 0){
                        msleep(500);
			continue;
                }
		break;
	}
	return ret;
}

static int 
RAYDIUM_i2c_read(
	struct i2c_client *client,
	uint8_t cmd, 
	uint8_t *data, 
	int length)
{
	int ret;
        struct i2c_msg msgs[] = {
		{.addr = client->addr, .flags = 0, .len = 1, .buf = &cmd,},
		{.addr = client->addr, .flags = I2C_M_RD, .len = length, .buf = data,}
        };

        ret = RAYDIUM_i2c_transfer(client, msgs, 2);
	if(ret < 0){
		printk(RAYDIUM_ERROR_LEVEL "%s, i2c read error, ret %d\n", __func__, ret);
	}
	return ret;
}

static int 
RAYDIUM_i2c_process_and_report(
	void)
{
	int i, len, ret, x, y;
	//[L]int z=5;
	int z=1;
	int w=10;
	 unsigned char TPbuf[1]={0};
        unsigned char buf[20]={0};

		// to get correct touch point numbers 
		ret = RAYDIUM_i2c_read(i2c.client, RAYDIUM_TP_CMD_TPoints, TPbuf, 1);
	if(ret < 0){
		return ret;
	}
		len = TPbuf[0]&0x07; 	// get correct point number, this TP support max is 4 points
	if(!len) 	
		{
			input_report_key(i2c.input_dev, BTN_TOUCH, 0);
			input_report_key(i2c.input_dev, BTN_2, 0);
		
			input_report_abs(i2c.input_dev, ABS_MT_TOUCH_MAJOR, 0);
			input_report_abs(i2c.input_dev, ABS_MT_WIDTH_MAJOR, 0);
		
			input_report_abs(i2c.input_dev, ABS_MT_POSITION_X, 0);
			input_report_abs(i2c.input_dev, ABS_MT_POSITION_Y, 0);

			input_mt_sync(i2c.input_dev);		
			input_sync(i2c.input_dev);
			//[L_mvdebug]printk(RAYDIUM_DEBUG_LEVEL "%s read TPs get  %d\n", __func__, TPbuf[0]);
			return 0;

		}

		udelay(5);
		
		//from 0x11 to get the data of each point
       	ret = RAYDIUM_i2c_read(i2c.client, RAYDIUM_TP_CMD_READ_ADD_DATA, buf, 20);
	if(ret < 0){
		return ret;
	}

	// get point data and report to system 
	for(i=0; i<len; i++){

		x = (int)buf[(i * 5)+0] << 8 | (int)buf[(i * 5)+1];
		y = (int)buf[(i * 5)+2] << 8 | (int)buf[(i * 5)+3];

		if (i != 0) {
			input_report_key(i2c.input_dev, ABS_MT_TRACKING_ID, i);
			input_report_abs(i2c.input_dev, ABS_MT_POSITION_X, x);
			input_report_abs(i2c.input_dev, ABS_MT_POSITION_Y, y);
			input_report_abs(i2c.input_dev, ABS_MT_TOUCH_MAJOR, z);
			input_report_abs(i2c.input_dev, ABS_MT_WIDTH_MAJOR, w);
			input_mt_sync(i2c.input_dev);  		// report the point data to android 
		} else if (i == 0) {
			/* single touch */
			input_report_abs(i2c.input_dev, ABS_X, x);
			input_report_abs(i2c.input_dev, ABS_Y, y);
			input_report_key(i2c.input_dev, BTN_TOUCH, 1);
			input_report_key(i2c.input_dev, BTN_2, 1);
			input_sync(i2c.input_dev);
		}
	}
	
	input_sync(i2c.input_dev);

        return 0;
}

//Luna add

static int get_INT(void)
{

	int gpio = pxa_irq_to_gpio(i2c.client->irq);
	int INTvalue;
		INTvalue = gpio_get_value(gpio) >> 3;

	return INTvalue;
}

//Luna 0302 add+-
static void 
RAYDIUM_i2c_irq_work_queue_func(
	struct work_struct *work)
{
	if(RAYDIUM_i2c_process_and_report() < 0){
		msleep(3000);
		printk(RAYDIUM_ERROR_LEVEL "%s, process error\n", __func__);
	}
	msleep(5);
	
//Luna++ check irq pin to do polling, on raydium is low to high and keep high when detect finger 
	while( get_INT()==1){
		
		if(kthread_should_stop()){
			printk(RAYDIUM_DEBUG_LEVEL "%s, stop\n", __func__);
			break;
		}

		if(RAYDIUM_i2c_process_and_report() < 0){
			msleep(3000);
			printk(RAYDIUM_ERROR_LEVEL "%s, process error\n", __func__);
		}
	}
//Luna+-
	enable_irq(i2c.client->irq);
}


static irqreturn_t 
RAYDIUM_i2c_isr(
	int irq, void *dev_id)
{
	disable_irq_nosync(irq);	//[Luna_0302] use dose not wait disable irq, when use disable_irq_sync, system would be hang up 
	queue_work(i2c.irq_work_queue, &i2c.irq_work);

	return IRQ_HANDLED;
}

static int 
RAYDIUM_i2c_polling_thread(
	void *arg)
{
	while(1){
		if(kthread_should_stop()){
			printk(RAYDIUM_DEBUG_LEVEL "%s, stop\n", __func__);
			break;
		}

		msleep(10);
		
		if(i2c.stop_polling){
			msleep(1000);
			continue;
		}

		if(RAYDIUM_i2c_process_and_report() < 0){
			msleep(3000);
			printk(RAYDIUM_ERROR_LEVEL "%s, process error\n", __func__);
		}
	}
	printk(RAYDIUM_DEBUG_LEVEL "%s, exit\n", __func__);
	return 0;
}

static int 
RAYDIUM_i2c_suspend(
	struct i2c_client *client, pm_message_t mesg)
{
	if(i2c.valid_irq_request != 0){
		disable_irq(i2c.client->irq);
                printk(RAYDIUM_DEBUG_LEVEL "%s, disable i2c irq\n", __func__);
	}
	else{
		i2c.stop_polling = 1;
 	       	printk(RAYDIUM_DEBUG_LEVEL "%s, stop i2c thread polling\n", __func__);
  	}
	return 0;
}

static int 
RAYDIUM_i2c_resume(
	struct i2c_client *client)
{
        if(i2c.valid_irq_request != 0){
                enable_irq(i2c.client->irq);			
        }
	else{
		i2c.stop_polling = 0;
        	printk(RAYDIUM_DEBUG_LEVEL "%s, start i2c thread polling\n", __func__);			
	}
	return 0;
}

static void
RAYDIUM_i2c_shutdown(
        struct i2c_client *client)
{
        printk(RAYDIUM_DEBUG_LEVEL "%s\n", __func__);
        i2c.stop_polling = 1;
}

static int 
RAYDIUM_i2c_probe(
	struct i2c_client *client, 
	const struct i2c_device_id *id)
{

	i2c.client = client;
        printk(RAYDIUM_DEBUG_LEVEL "%s, i2c new style format\n", __func__);
	return 0;
}

static int 
RAYDIUM_i2c_remove(
	struct i2c_client *client)
{
	printk(RAYDIUM_DEBUG_LEVEL "%s\n", __func__);
	i2c.stop_polling = 1;
	return 0;
}


static int
RAYDIUM_i2c_read_tp_info(
	void)
{
	int res_len, posMx, posMy;
	unsigned char bufX[1]={0};
	unsigned char bufY[1]={0};
	unsigned char buf[1]={0};
	unsigned char bufXX[1]={0};
	unsigned char bufYY[1]={0};

        res_len = 2;
        if(RAYDIUM_i2c_read(i2c.client, RAYDIUM_TP_CMD_MaxX, bufX, 1) < 0){
		return -1;
	}

	 if(RAYDIUM_i2c_read(i2c.client, RAYDIUM_TP_CMD_MaxX2, bufXX, 1) < 0){
		return -1;
	}	

	if(RAYDIUM_i2c_read(i2c.client, RAYDIUM_TP_CMD_MaxY, bufY, 1) < 0){
		return -1;
	}	

	if(RAYDIUM_i2c_read(i2c.client, RAYDIUM_TP_CMD_MaxY2, bufYY, 1) < 0){
		return -1;
	}

	if(RAYDIUM_i2c_read(i2c.client, 0x01, buf, 1) < 0){
		return -1;
	}	

	posMx = ((bufX[0] << 8) | bufXX[0]);
	posMy = ((bufY[0] << 8) | bufYY[0]);

	i2c.max_x = posMx;
	i2c.max_y = posMy;

//[L]	printk("%s, bufX 0 is %d. bufY 0 is %d.\n", __func__,  bufX[0],bufY[0]);
//[L]	printk("%s, the Max XX is %d. Max YY is % d\n", __func__,   bufXX[0],  bufYY[0]);
	printk("%s, the Max X is %d. Max Y is % d\n", __func__,   i2c.max_x,  i2c.max_y);
	printk("IntMode value is % d\n", buf[0]);
	
	return 0;
}

static int 
RAYDIUM_i2c_register_device(
	void)
{
	int ret = i2c_add_driver(&RAYDIUM_i2c_driver);
	if(ret == 0){
		i2c.valid_i2c_register = 1;				// after add i2c dirver success add counter to set as flag 
		printk(RAYDIUM_DEBUG_LEVEL "%s, add i2c device, success\n", __func__);
		if(i2c.client == NULL){
			printk(RAYDIUM_ERROR_LEVEL "%s, no i2c board information\n", __func__);
			return -1;
		}
		printk(RAYDIUM_DEBUG_LEVEL "%s, client.addr: 0x%X\n", __func__, (unsigned int)i2c.client->addr);
		printk(RAYDIUM_DEBUG_LEVEL "%s, client.adapter: 0x%X\n", __func__, (unsigned int)i2c.client->adapter);
		printk(RAYDIUM_DEBUG_LEVEL "%s, client.driver: 0x%X\n", __func__, (unsigned int)i2c.client->driver);
		if((i2c.client->addr == 0) || (i2c.client->adapter == 0) || (i2c.client->driver == 0)){
			printk(RAYDIUM_ERROR_LEVEL "%s, invalid register\n", __func__);
			return ret;
		}

		//Luna remove from command to get TP information Luna_0306 --> dose not need after test 
		RAYDIUM_i2c_read_tp_info();

		i2c.input_dev = input_allocate_device();
		if(i2c.input_dev == NULL){
			printk(RAYDIUM_ERROR_LEVEL "%s, allocate input device, error\n", __func__);
			return -1;
		}

		//Luna_0306 modify setting method, read touch ponit from 0x10 bit 0~2 and max touchpoint is 4
		RAYDIUM_set_input_param(i2c.input_dev, 4, TS_MAX_X, TS_MAX_Y);
		//RAYDIUM_set_input_param(i2c.input_dev, 4, i2c.max_x, i2c.max_y);
		
        	ret = input_register_device(i2c.input_dev);
        	if(ret){
               		printk(RAYDIUM_ERROR_LEVEL "%s, register input device, error\n", __func__);
                	return ret;
        	}
               	printk(RAYDIUM_ERROR_LEVEL "%s, register input device, success\n", __func__);
		i2c.valid_input_register = 1;

	if(i2c.client->irq != 0){
		i2c.irq_work_queue = create_singlethread_workqueue("RAYDIUM_i2c_irq_queue");
		if(i2c.irq_work_queue){
			INIT_WORK(&i2c.irq_work, RAYDIUM_i2c_irq_work_queue_func);
			// 0309 aftre check find the raydium INT behaver is low -> high -> low, when detect finger INT pin would become high then to low to get data
			if(request_irq(i2c.client->irq, RAYDIUM_i2c_isr, IRQF_DISABLED |IRQF_TRIGGER_FALLING, "RAYDIUM_i2c_irq", &i2c))
			{
				printk(RAYDIUM_ERROR_LEVEL "%s, request irq, error\n", __func__);
			}
			else{
				i2c.valid_irq_request = 1;
                        	printk(RAYDIUM_ERROR_LEVEL "%s, request irq, success\n", __func__);
			}
		}
	}
	else{
		i2c.stop_polling = 0;
        	i2c.thread = kthread_create(RAYDIUM_i2c_polling_thread, NULL, "RAYDIUM_i2c_thread");
        	if(i2c.thread == (struct task_struct*)ERR_PTR){
            		i2c.thread = NULL;
            		printk(RAYDIUM_ERROR_LEVEL "%s, kthread create, error\n", __func__);
        	}
        	else{
            		wake_up_process(i2c.thread);
        	}
	}
	}
	else{
		printk(RAYDIUM_ERROR_LEVEL "%s, add i2c device, error\n", __func__);
		return ret;
	}
	return 0;
}

static int 
RAYDIUM_init(
	void)
{
	int ret = 0;

	printk(RAYDIUM_DEBUG_LEVEL "%s\n", __func__);

    	memset(&dev, 0, sizeof(struct dev_data));
    	memset(&i2c, 0, sizeof(struct i2c_data));

	sema_init(&i2c.wr_sem, 1);
	
	ret = RAYDIUM_i2c_register_device();
	if(ret < 0){
		printk(RAYDIUM_ERROR_LEVEL "%s, register i2c device, error\n", __func__);
		return ret;
	}
	
	return 0;
}

static void 
RAYDIUM_exit(
	void)
{
	if(i2c.client->irq != 0){
        	if(i2c.valid_irq_request != 0){
                	free_irq(i2c.client->irq, &i2c);
                	printk(RAYDIUM_DEBUG_LEVEL "%s, free irq\n", __func__);
                	if(i2c.irq_work_queue){
                        	destroy_workqueue(i2c.irq_work_queue);
                        	printk(RAYDIUM_DEBUG_LEVEL "%s, destory work queue\n", __func__);
                	}
        	}
	}
	else{
        	if(i2c.thread != NULL){
                	kthread_stop(i2c.thread);
                	printk(RAYDIUM_DEBUG_LEVEL "%s, stop i2c thread\n", __func__);
        	}
	}
        if(i2c.valid_i2c_register != 0){
                i2c_del_driver(&RAYDIUM_i2c_driver);
                printk(RAYDIUM_DEBUG_LEVEL "%s, delete i2c driver\n", __func__);
        }
        if(i2c.valid_input_register != 0){
                input_unregister_device(i2c.input_dev);
                printk(RAYDIUM_DEBUG_LEVEL "%s, unregister i2c input device\n", __func__);
        }
        
	cdev_del(&dev.cdev);
	printk(RAYDIUM_DEBUG_LEVEL "%s\n", __func__);
}

module_init(RAYDIUM_init);
module_exit(RAYDIUM_exit);

