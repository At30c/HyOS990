// SPDX-License-Identifier: GPL-2.0
/*
 * HyOS990 hyperos_perf: the HyperOS (Qualcomm/Xiaomi) performance hints on the Exynos controls.
 * By At30c. Design and mapping: docs/hyperos-perf/ in HyOS990.
 *
 * The vendor HAL (vendor.qti.hardware.perf2.IPerf + vendor.xiaomi.hardware.uniperf.IUniperf,
 * modules/exynos990/hyperos_perf/hal) forwards every hint with one write of a struct
 * hyperos_perf_req to /dev/hyperos_perf. Here each hint falls into a behaviour class (touch,
 * scroll, animation, launch, heavy, lock) and the class applies, for the hint duration:
 *   - PM QoS minimum of the A76 (cluster 1) and M5 (cluster 2) CPUs,
 *   - PM QoS minimum of the Mali GPU and of the memory interface (MIF),
 *   - the EMS boost level of the current emstune mode.
 * PM QoS and EMS release the timed requests by themselves and arbitrate concurrent ones (the
 * highest floor wins), so there is no timer or arbitration code here. No Qualcomm value is used:
 * the defaults are Exynos 990 steps, tunable at run time in /sys/kernel/hyperos_perf/<class>
 * ("cl1 cl2 gpu mif ems default_ms max_ms", frequencies in kHz, 0 = no floor).
 * /sys/kernel/hyperos_perf/enable (1/0) turns the actions off (hints are still counted) and
 * /sys/kernel/hyperos_perf/stats lists how many times each hint arrived.
 *
 * Thermal scenes: HyperOS writes its thermal scene (PowerKeeper/system_server) to
 * /sys/class/thermal/thermal_message/sconfig, which forwards it here. Each scene may carry
 * frequency caps (PM QoS maximum of cluster 1, cluster 2 and the GPU, kHz), set at run time with
 * "scene cl1_max cl2_max gpu_max" in /sys/kernel/hyperos_perf/scenes (0 = no cap; all 0 removes
 * the entry). The Xiaomi scene numbers come from encrypted configs, so the table starts empty and
 * every scene seen is counted in stats ("scene N count") to be mapped from a device log; the
 * current one is in /sys/kernel/hyperos_perf/scene.
 */
#include <linux/ems.h>
#include <linux/fs.h>
#include <linux/kobject.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pm_qos.h>
#include <linux/slab.h>
#include <linux/sysfs.h>
#include <linux/uaccess.h>

/* Record written by the HAL (16 bytes, host endian). */
struct hyperos_perf_req {
	u32 op;		/* HP_OP_* */
	u32 hint;	/* VENDOR_HINT_* id (or Xiaomi id with HP_OP_XIAOMI) */
	s32 type;	/* hint type (Scroll/Launch sub type) */
	s32 duration;	/* ms; <= 0 = class default */
};

enum { HP_OP_HINT = 1, HP_OP_RELEASE = 2, HP_OP_LOCK = 3, HP_OP_UNLOCK = 4, HP_OP_EVENT = 5,
       HP_OP_XIAOMI = 6 };

enum { HP_TOUCH, HP_SCROLL, HP_ANIM, HP_LAUNCH, HP_HEAVY, HP_LOCK, HP_CLASSES };

static const char * const hp_class_name[HP_CLASSES] = {
	"touch", "scroll", "anim", "launch", "heavy", "lock"
};

struct hp_class {
	/* tunables */
	s32 cl1, cl2, gpu, mif, ems, default_ms, max_ms;
	/* requests */
	struct pm_qos_request q_cl1, q_cl2, q_gpu, q_mif;
	struct emstune_mode_request ems_req;
	struct kobj_attribute attr;
};

/* Defaults: moderate Exynos 990 floors (kHz), to be tuned on the device. */
static struct hp_class hp_classes[HP_CLASSES] = {
	[HP_TOUCH]  = { 1352000,       0, 455000,       0, 1,  100,   200 },
	[HP_SCROLL] = { 1690000, 1794000, 702000, 1352000, 1, 1000,  3000 },
	[HP_ANIM]   = { 1690000,       0, 702000, 1352000, 1,  400,  1500 },
	[HP_LAUNCH] = { 2210000, 2400000, 702000, 2028000, 1,  600,  3000 },
	[HP_HEAVY]  = { 1690000, 1794000, 572000, 1539000, 1, 2000, 10000 },
	[HP_LOCK]   = { 1690000,       0, 455000,       0, 0,  500,  3000 },
};

#define HP_STATS_BASE	0x1000
#define HP_STATS_SIZE	0x200
static atomic_t hp_stats[HP_STATS_SIZE];
static atomic_t hp_stats_other, hp_stats_xiaomi, hp_stats_lock, hp_stats_event;
static bool hp_enable = true;
static DEFINE_MUTEX(hp_lock);

/* Thermal scenes (sconfig): caps per scene and how often each one was entered. */
#define HP_SCENES	32
struct hp_scene {
	s32 id, cl1, cl2, gpu;
};
static struct hp_scene hp_scene_caps[HP_SCENES];
static int hp_scene_count;
static struct { s32 id; atomic_t seen; } hp_scene_seen[HP_SCENES];
static s32 hp_scene_cur = -1;
static struct pm_qos_request hp_cap_cl1, hp_cap_cl2, hp_cap_gpu;
static bool hp_ready;
static void hp_scene_apply_locked(void);

/* VENDOR_HINT_* ids (android.util.BoostFramework of the HyperOS framework.jar). */
static int hp_class_of(u32 hint)
{
	switch (hint) {
	case 0x1042: case 0x1043: case 0x1085:			/* FIRST_DRAW, TAP_EVENT, TOUCH_BOOST */
		return HP_TOUCH;
	case 0x11a0:					/* Xiaomi SpeedUI scene (UniperfHintMapsConfig) */
	case 0x1080: case 0x10a6: case 0x1087: case 0x1051:	/* SCROLL, 0x10A6, DRAG, DRAG_START */
		return HP_SCROLL;
	case 0x1083: case 0x10a9: case 0x1084: case 0x1089: case 0x1090:
		return HP_ANIM;		/* ANIM, EXIT_ANIM, ACTIVITY, ROTATION_LATENCY/ANIM */
	case 0x1081: case 0x1082: case 0x10a1: case 0x10a0: case 0x109f:
		return HP_LAUNCH;	/* FIRST/SUBSEQ_LAUNCH, WARM_LAUNCH, BINDAPP, IME_LAUNCH */
	case 0x11c0:					/* unnamed donor hint, 4 s cpufreq/gpu/memlat */
	case 0x1091: case 0x10aa: case 0x10ab: case 0x10ac: case 0x10ad: case 0x1088: case 0x1086:
		return HP_HEAVY;	/* PERFORMANCE_MODE, SCENARIO_*, PACKAGE_INSTALL, MTP */
	default:
		return -1;
	}
}

static void hp_apply(int c, s32 duration)
{
	struct hp_class *k = &hp_classes[c];
	unsigned long us;

	if (duration <= 0)
		duration = k->default_ms;
	if (duration > k->max_ms)
		duration = k->max_ms;
	us = (unsigned long)duration * USEC_PER_MSEC;
	mutex_lock(&hp_lock);
	if (k->cl1)
		pm_qos_update_request_timeout(&k->q_cl1, k->cl1, us);
	if (k->cl2)
		pm_qos_update_request_timeout(&k->q_cl2, k->cl2, us);
	if (k->gpu)
		pm_qos_update_request_timeout(&k->q_gpu, k->gpu, us);
	if (k->mif)
		pm_qos_update_request_timeout(&k->q_mif, k->mif, us);
	if (k->ems)
		emstune_boost_timeout(&k->ems_req, us);
	mutex_unlock(&hp_lock);
}

/*
 * HyOS990 (16/12/2026): a release (finger up, DRAG_END, the client ending its hint) used to drop the
 * class floors at once, but the heavy frames come right after it: the control center settling with
 * its blur, an app exit animation. Measured on y2slte: the GPU sat at 156-377 MHz and the 572/702 MHz
 * floors were active in 3% of the samples of a gesture test. Keep the floors for a short tail; explicit
 * locks still end at once.
 */
#define HP_RELEASE_TAIL_MS	300

static void hp_tail(struct pm_qos_request *q, s32 floor, unsigned long us)
{
	if (floor)
		pm_qos_update_request_timeout(q, floor, us);
	else
		pm_qos_update_request(q, 0);
}

static void hp_release(int c)
{
	struct hp_class *k = &hp_classes[c];
	unsigned long us = HP_RELEASE_TAIL_MS * USEC_PER_MSEC;

	mutex_lock(&hp_lock);
	if (c == HP_LOCK) {
		pm_qos_update_request(&k->q_cl1, 0);
		pm_qos_update_request(&k->q_cl2, 0);
		pm_qos_update_request(&k->q_gpu, 0);
		pm_qos_update_request(&k->q_mif, 0);
		emstune_boost(&k->ems_req, 0);
	} else {
		hp_tail(&k->q_cl1, k->cl1, us);
		hp_tail(&k->q_cl2, k->cl2, us);
		hp_tail(&k->q_gpu, k->gpu, us);
		hp_tail(&k->q_mif, k->mif, us);
		if (k->ems)
			emstune_boost_timeout(&k->ems_req, us);
		else
			emstune_boost(&k->ems_req, 0);
	}
	mutex_unlock(&hp_lock);
}

static ssize_t hp_write(struct file *file, const char __user *buf, size_t len, loff_t *ppos)
{
	struct hyperos_perf_req req;
	int c;

	if (len != sizeof(req))
		return -EINVAL;
	if (copy_from_user(&req, buf, sizeof(req)))
		return -EFAULT;
	if (req.hint >= HP_STATS_BASE && req.hint < HP_STATS_BASE + HP_STATS_SIZE &&
	    req.op != HP_OP_XIAOMI)
		atomic_inc(&hp_stats[req.hint - HP_STATS_BASE]);
	switch (req.op) {
	case HP_OP_HINT:
		c = hp_class_of(req.hint);
		if (c < 0) {
			if (req.hint == 0x1052)		/* DRAG_END ends the drag/scroll boost */
				c = HP_SCROLL, req.op = HP_OP_RELEASE;
			else {
				atomic_inc(&hp_stats_other);
				return len;
			}
		}
		break;
	case HP_OP_RELEASE:
		c = hp_class_of(req.hint);
		if (c < 0)
			return len;
		break;
	case HP_OP_LOCK:
	case HP_OP_UNLOCK:
		atomic_inc(&hp_stats_lock);
		c = HP_LOCK;
		break;
	case HP_OP_EVENT:
		atomic_inc(&hp_stats_event);
		return len;
	case HP_OP_XIAOMI:	/* Xiaomi hint ids: counted until UniperfHintMapsConfig is mapped */
		atomic_inc(&hp_stats_xiaomi);
		return len;
	default:
		return -EINVAL;
	}
	if (!READ_ONCE(hp_enable))
		return len;
	if (req.op == HP_OP_RELEASE || req.op == HP_OP_UNLOCK)
		hp_release(c);
	else
		hp_apply(c, req.duration);
	return len;
}

static const struct file_operations hp_fops = {
	.owner = THIS_MODULE,
	.write = hp_write,
	.llseek = noop_llseek,
};

static struct miscdevice hp_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "hyperos_perf",
	.fops = &hp_fops,
	.mode = 0660,
};

static ssize_t class_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	struct hp_class *k = container_of(attr, struct hp_class, attr);

	return scnprintf(buf, PAGE_SIZE, "%d %d %d %d %d %d %d\n", k->cl1, k->cl2, k->gpu, k->mif,
			 k->ems, k->default_ms, k->max_ms);
}

static ssize_t class_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf,
			   size_t count)
{
	struct hp_class *k = container_of(attr, struct hp_class, attr);
	s32 v[7];

	if (sscanf(buf, "%d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) != 7)
		return -EINVAL;
	if (v[0] < 0 || v[1] < 0 || v[2] < 0 || v[3] < 0 || v[5] <= 0 || v[6] < v[5] || v[6] > 60000)
		return -EINVAL;
	mutex_lock(&hp_lock);
	k->cl1 = v[0]; k->cl2 = v[1]; k->gpu = v[2]; k->mif = v[3];
	k->ems = !!v[4]; k->default_ms = v[5]; k->max_ms = v[6];
	mutex_unlock(&hp_lock);
	return count;
}

static ssize_t enable_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", READ_ONCE(hp_enable));
}

static ssize_t enable_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf,
			    size_t count)
{
	bool on;
	int c;

	if (kstrtobool(buf, &on))
		return -EINVAL;
	WRITE_ONCE(hp_enable, on);
	if (!on)
		for (c = 0; c < HP_CLASSES; c++)
			hp_release(c);
	mutex_lock(&hp_lock);
	hp_scene_apply_locked();
	mutex_unlock(&hp_lock);
	return count;
}

static ssize_t stats_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	ssize_t n = 0;
	int i, v;

	for (i = 0; i < HP_STATS_SIZE; i++) {
		v = atomic_read(&hp_stats[i]);
		if (v)
			n += scnprintf(buf + n, PAGE_SIZE - n, "0x%04x %d\n", HP_STATS_BASE + i, v);
	}
	n += scnprintf(buf + n, PAGE_SIZE - n, "unmapped %d\nlock %d\nevent %d\nxiaomi %d\n",
		       atomic_read(&hp_stats_other), atomic_read(&hp_stats_lock),
		       atomic_read(&hp_stats_event), atomic_read(&hp_stats_xiaomi));
	for (i = 0; i < HP_SCENES; i++) {
		v = atomic_read(&hp_scene_seen[i].seen);
		if (v)
			n += scnprintf(buf + n, PAGE_SIZE - n, "scene %d %d\n",
				       hp_scene_seen[i].id, v);
	}
	return n;
}

/* Caps of the current scene; called with hp_lock held. */
static void hp_scene_apply_locked(void)
{
	s32 cl1 = PM_QOS_CLUSTER1_FREQ_MAX_DEFAULT_VALUE, cl2 = PM_QOS_CLUSTER2_FREQ_MAX_DEFAULT_VALUE;
	s32 gpu = PM_QOS_GPU_FREQ_MAX_DEFAULT_VALUE;
	int i;

	if (READ_ONCE(hp_enable)) {
		for (i = 0; i < hp_scene_count; i++) {
			if (hp_scene_caps[i].id != hp_scene_cur)
				continue;
			if (hp_scene_caps[i].cl1)
				cl1 = hp_scene_caps[i].cl1;
			if (hp_scene_caps[i].cl2)
				cl2 = hp_scene_caps[i].cl2;
			if (hp_scene_caps[i].gpu)
				gpu = hp_scene_caps[i].gpu;
			break;
		}
	}
	pm_qos_update_request(&hp_cap_cl1, cl1);
	pm_qos_update_request(&hp_cap_cl2, cl2);
	pm_qos_update_request(&hp_cap_gpu, gpu);
}

/* thermal_message sconfig store (drivers/thermal/thermal_core.c). */
void hyperos_perf_thermal_scene(int scene)
{
	int i;

	if (!READ_ONCE(hp_ready))
		return;
	for (i = 0; i < HP_SCENES; i++) {
		if (hp_scene_seen[i].id == scene && atomic_read(&hp_scene_seen[i].seen)) {
			atomic_inc(&hp_scene_seen[i].seen);
			break;
		}
		if (!atomic_read(&hp_scene_seen[i].seen)) {
			hp_scene_seen[i].id = scene;
			atomic_set(&hp_scene_seen[i].seen, 1);
			break;
		}
	}
	mutex_lock(&hp_lock);
	if (hp_scene_cur != scene)
		pr_info("hyperos_perf: thermal scene %d -> %d\n", hp_scene_cur, scene);
	hp_scene_cur = scene;
	hp_scene_apply_locked();
	mutex_unlock(&hp_lock);
}
EXPORT_SYMBOL_GPL(hyperos_perf_thermal_scene);

static ssize_t scene_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", READ_ONCE(hp_scene_cur));
}

static ssize_t scenes_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	ssize_t n = 0;
	int i;

	mutex_lock(&hp_lock);
	for (i = 0; i < hp_scene_count; i++)
		n += scnprintf(buf + n, PAGE_SIZE - n, "%d %d %d %d\n", hp_scene_caps[i].id,
			       hp_scene_caps[i].cl1, hp_scene_caps[i].cl2, hp_scene_caps[i].gpu);
	mutex_unlock(&hp_lock);
	return n;
}

/* "scene cl1_max cl2_max gpu_max" adds or replaces an entry; all caps 0 removes it. */
static ssize_t scenes_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf,
			    size_t count)
{
	struct hp_scene s;
	int i;

	if (sscanf(buf, "%d %d %d %d", &s.id, &s.cl1, &s.cl2, &s.gpu) != 4 ||
	    s.cl1 < 0 || s.cl2 < 0 || s.gpu < 0)
		return -EINVAL;
	mutex_lock(&hp_lock);
	for (i = 0; i < hp_scene_count && hp_scene_caps[i].id != s.id; i++)
		;
	if (!s.cl1 && !s.cl2 && !s.gpu) {
		if (i < hp_scene_count)
			hp_scene_caps[i] = hp_scene_caps[--hp_scene_count];
	} else if (i < hp_scene_count) {
		hp_scene_caps[i] = s;
	} else if (hp_scene_count < HP_SCENES) {
		hp_scene_caps[hp_scene_count++] = s;
	} else {
		mutex_unlock(&hp_lock);
		return -ENOSPC;
	}
	hp_scene_apply_locked();
	mutex_unlock(&hp_lock);
	return count;
}

static struct kobj_attribute hp_enable_attr = __ATTR(enable, 0664, enable_show, enable_store);
static struct kobj_attribute hp_stats_attr = __ATTR(stats, 0444, stats_show, NULL);
static struct kobj_attribute hp_scene_attr = __ATTR(scene, 0444, scene_show, NULL);
static struct kobj_attribute hp_scenes_attr = __ATTR(scenes, 0664, scenes_show, scenes_store);
static struct kobject *hp_kobj;

static int __init hyperos_perf_init(void)
{
	int c, ret;

	for (c = 0; c < HP_CLASSES; c++) {
		struct hp_class *k = &hp_classes[c];

		pm_qos_add_request(&k->q_cl1, PM_QOS_CLUSTER1_FREQ_MIN, 0);
		pm_qos_add_request(&k->q_cl2, PM_QOS_CLUSTER2_FREQ_MIN, 0);
		pm_qos_add_request(&k->q_gpu, PM_QOS_GPU_THROUGHPUT_MIN, 0);
		pm_qos_add_request(&k->q_mif, PM_QOS_BUS_THROUGHPUT, 0);
		emstune_add_request(&k->ems_req);
		sysfs_attr_init(&k->attr.attr);
		k->attr.attr.name = hp_class_name[c];
		k->attr.attr.mode = 0664;
		k->attr.show = class_show;
		k->attr.store = class_store;
	}
	pm_qos_add_request(&hp_cap_cl1, PM_QOS_CLUSTER1_FREQ_MAX, PM_QOS_CLUSTER1_FREQ_MAX_DEFAULT_VALUE);
	pm_qos_add_request(&hp_cap_cl2, PM_QOS_CLUSTER2_FREQ_MAX, PM_QOS_CLUSTER2_FREQ_MAX_DEFAULT_VALUE);
	pm_qos_add_request(&hp_cap_gpu, PM_QOS_GPU_THROUGHPUT_MAX, PM_QOS_GPU_FREQ_MAX_DEFAULT_VALUE);
	hp_kobj = kobject_create_and_add("hyperos_perf", kernel_kobj);
	if (!hp_kobj)
		return -ENOMEM;
	ret = sysfs_create_file(hp_kobj, &hp_enable_attr.attr);
	ret = ret ?: sysfs_create_file(hp_kobj, &hp_stats_attr.attr);
	ret = ret ?: sysfs_create_file(hp_kobj, &hp_scene_attr.attr);
	ret = ret ?: sysfs_create_file(hp_kobj, &hp_scenes_attr.attr);
	for (c = 0; !ret && c < HP_CLASSES; c++)
		ret = sysfs_create_file(hp_kobj, &hp_classes[c].attr.attr);
	ret = ret ?: misc_register(&hp_misc);
	if (ret) {
		pr_err("hyperos_perf: init failed (%d)\n", ret);
		return ret;
	}
	WRITE_ONCE(hp_ready, true);
	pr_info("hyperos_perf: ready (/dev/hyperos_perf, /sys/kernel/hyperos_perf)\n");
	return 0;
}
late_initcall(hyperos_perf_init);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("At30c");
MODULE_DESCRIPTION("HyperOS performance hints on the Exynos PM QoS and EMS controls");
