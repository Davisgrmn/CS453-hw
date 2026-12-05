/* Character-driver adaptation of the assignment's Hello/Hello.c skeleton. */
#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>

#include "scanner_core.h"

#define DEVNAME "Scanner"
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Davis Garman");
MODULE_DESCRIPTION("CS453 HW5 binary-safe per-open scanner character driver");

typedef struct {
    dev_t devno;
    struct cdev cdev;
    struct scanner_core defaults;
} Device; /* Per-module registration and immutable default separator set. */

typedef struct {
    struct scanner_core scanner;
    unsigned char *data;
    int separators_next;
    struct mutex mutex;
} File; /* One instance per open; dup/fork share this same instance. */

static Device device;

static int scanner_open(struct inode *inode, struct file *filp)
{
    File *file = kzalloc(sizeof(*file), GFP_KERNEL);
    int err;

    if (!file)
        return -ENOMEM;
    file->scanner = device.defaults;
    mutex_init(&file->mutex);
    err = nonseekable_open(inode, filp);
    if (err) {
        mutex_destroy(&file->mutex);
        kfree(file);
        return err;
    }
    filp->private_data = file;
    return 0;
}

static int scanner_release(struct inode *inode, struct file *filp)
{
    File *file = filp->private_data;

    (void)inode;
    vfree(file->data);
    mutex_destroy(&file->mutex);
    kfree(file);
    return 0;
}

static ssize_t scanner_read(struct file *filp, char __user *buf,
                            size_t count, loff_t *f_pos)
{
    File *file = filp->private_data;
    struct scanner_core next;
    size_t offset = 0;
    ssize_t n;

    (void)f_pos;
    if (!count)
        return 0;
    if (mutex_lock_interruptible(&file->mutex))
        return -ERESTARTSYS;
    /* A failed copy_to_user must not consume input or a token boundary. */
    next = file->scanner;
    n = scanner_core_read(&next, count, &offset);
    if (n > 0 && copy_to_user(buf, file->data + offset, (size_t)n))
        n = -EFAULT;
    else
        file->scanner = next;
    mutex_unlock(&file->mutex);
    return n;
}

static ssize_t scanner_write(struct file *filp, const char __user *buf,
                             size_t count, loff_t *f_pos)
{
    File *file = filp->private_data;
    unsigned char *copy = NULL;
    ssize_t result;

    (void)f_pos;
    if (mutex_lock_interruptible(&file->mutex))
        return -ERESTARTSYS;
    if (count) {
        /* vmalloc permits inputs larger than a physically contiguous slab. */
        copy = vmalloc(count);
        if (!copy) {
            result = -ENOMEM;
            goto out;
        }
        if (copy_from_user(copy, buf, count)) {
            result = -EFAULT;
            goto out;
        }
    }
    if (file->separators_next) {
        scanner_core_separators(&file->scanner, copy, count);
        file->separators_next = 0;
    } else {
        unsigned char *old = file->data;
        file->data = copy;
        copy = NULL;
        scanner_core_reset(&file->scanner, file->data, count);
        vfree(old);
    }
    result = (ssize_t)count;
out:
    vfree(copy);
    mutex_unlock(&file->mutex);
    return result;
}

static long scanner_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
    File *file = filp->private_data;

    (void)arg;
    if (cmd != 0)
        return -ENOTTY;
    if (mutex_lock_interruptible(&file->mutex))
        return -ERESTARTSYS;
    file->separators_next = 1;
    mutex_unlock(&file->mutex);
    return 0;
}

static const struct file_operations ops = {
    .owner = THIS_MODULE,
    .open = scanner_open,
    .release = scanner_release,
    .read = scanner_read,
    .write = scanner_write,
    .unlocked_ioctl = scanner_ioctl,
    /* nonseekable_open disables seeks; NULL also works on newer kernels
     * where the old no_llseek helper is no longer exported.
     */
    .llseek = NULL,
};

static int __init scanner_init(void)
{
    static const unsigned char separators[] = {' ', '\t', '\n', '\r'};
    int err;

    scanner_core_init(&device.defaults, separators, sizeof(separators));
    err = alloc_chrdev_region(&device.devno, 0, 1, DEVNAME);
    if (err)
        return err;
    cdev_init(&device.cdev, &ops);
    device.cdev.owner = THIS_MODULE;
    err = cdev_add(&device.cdev, device.devno, 1);
    if (err) {
        unregister_chrdev_region(device.devno, 1);
        return err;
    }
    pr_info("Scanner: loaded, major=%u minor=%u\n",
            MAJOR(device.devno), MINOR(device.devno));
    return 0;
}

static void __exit scanner_exit(void)
{
    cdev_del(&device.cdev);
    unregister_chrdev_region(device.devno, 1);
    pr_info("Scanner: unloaded\n");
}

module_init(scanner_init);
module_exit(scanner_exit);
