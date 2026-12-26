/* ctlset - list ALSA controls and set boolean/integer ones (no libasound).
 *
 * usage: ctlset <dev> LIST [filter]
 *        ctlset <dev> SET "<control name>" <0|1|int>
 *        ctlset <dev> GET "<control name>"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sound/asound.h>

static const char *type_name(unsigned t)
{
	switch (t) {
	case SNDRV_CTL_ELEM_TYPE_BOOLEAN: return "bool";
	case SNDRV_CTL_ELEM_TYPE_INTEGER: return "int";
	case SNDRV_CTL_ELEM_TYPE_ENUMERATED: return "enum";
	case SNDRV_CTL_ELEM_TYPE_BYTES: return "bytes";
	case SNDRV_CTL_ELEM_TYPE_IEC958: return "iec958";
	default: return "?";
	}
}

static int elem_info(int fd, struct snd_ctl_elem_id *id,
		      struct snd_ctl_elem_info *info)
{
	memset(info, 0, sizeof(*info));
	info->id = *id;
	return ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, info);
}

static int find_ctrl(int fd, const char *name, struct snd_ctl_elem_id *out)
{
	struct snd_ctl_elem_list list;
	struct snd_ctl_elem_id *ids;
	unsigned int i;
	int found = -1;

	memset(&list, 0, sizeof(list));
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0)
		return -1;
	if (!list.count)
		return -1;
	ids = calloc(list.count, sizeof(*ids));
	if (!ids)
		return -1;
	list.pids = ids;
	list.space = list.count;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
		free(ids);
		return -1;
	}
	for (i = 0; i < list.used; i++) {
		if (!strcmp(ids[i].name, name)) {
			*out = ids[i];
			found = 0;
			break;
		}
	}
	free(ids);
	return found;
}

static int ctl_list(int fd, const char *filter)
{
	struct snd_ctl_elem_list list;
	struct snd_ctl_elem_id *ids;
	struct snd_ctl_elem_info info;
	unsigned int i, k, n;

	memset(&list, 0, sizeof(list));
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
		perror("ELEM_LIST");
		return 1;
	}
	if (!list.count)
		return 0;
	ids = calloc(list.count, sizeof(*ids));
	if (!ids)
		return 1;
	list.pids = ids;
	list.space = list.count;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
		perror("ELEM_LIST");
		free(ids);
		return 1;
	}
	for (i = 0; i < list.used; i++) {
		if (filter && !strstr(ids[i].name, filter))
			continue;
		if (elem_info(fd, &ids[i], &info) < 0)
			continue;
		printf("%3u %-28s type=%-5s count=%u", ids[i].numid, ids[i].name,
		       type_name(info.type), info.count);
		if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) {
			n = info.value.enumerated.items;
			for (k = 0; k < n; k++) {
				memset(&info, 0, sizeof(info));
				info.id = ids[i];
				info.value.enumerated.item = k;
				if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0)
					break;
				printf(" [%u]=%s", k, info.value.enumerated.name);
			}
		}
		printf("\n");
	}
	free(ids);
	return 0;
}

static int ctl_set(int fd, const char *name, const char *value)
{
	struct snd_ctl_elem_id id;
	struct snd_ctl_elem_info info;
	struct snd_ctl_elem_value val;
	long v;

	if (find_ctrl(fd, name, &id) < 0) {
		fprintf(stderr, "control '%s' not found\n", name);
		return 1;
	}
	if (elem_info(fd, &id, &info) < 0) {
		perror("ELEM_INFO");
		return 1;
	}
	memset(&val, 0, sizeof(val));
	val.id = id;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &val) < 0) {
		perror("ELEM_READ");
		return 1;
	}
	v = strtol(value, NULL, 0);
	if (info.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN) {
		val.value.integer.value[0] = v ? 1 : 0;
	} else if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER) {
		val.value.integer.value[0] = (int)v;
	} else {
		fprintf(stderr, "'%s' is not a boolean/integer control (type %u)\n",
			name, info.type);
		return 1;
	}
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val) < 0) {
		perror("ELEM_WRITE");
		return 1;
	}
	printf("%s = %ld\n", name, v);
	return 0;
}

static int ctl_get(int fd, const char *name)
{
	struct snd_ctl_elem_id id;
	struct snd_ctl_elem_info info;
	struct snd_ctl_elem_value val;

	if (find_ctrl(fd, name, &id) < 0) {
		fprintf(stderr, "control '%s' not found\n", name);
		return 1;
	}
	if (elem_info(fd, &id, &info) < 0) {
		perror("ELEM_INFO");
		return 1;
	}
	memset(&val, 0, sizeof(val));
	val.id = id;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &val) < 0) {
		perror("ELEM_READ");
		return 1;
	}
	if (info.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN)
		printf("%s = %d\n", name, val.value.integer.value[0]);
	else if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER)
		printf("%s = %ld\n", name, val.value.integer.value[0]);
	else
		printf("%s = (type %u)\n", name, info.type);
	return 0;
}

int main(int argc, char *argv[])
{
	int fd;

	if (argc < 3) {
		fprintf(stderr, "usage: %s <dev> LIST [filter]\n"
				"       %s <dev> SET \"<control>\" <value>\n"
				"       %s <dev> GET \"<control>\"\n",
			argv[0], argv[0], argv[0]);
		return 2;
	}
	fd = open(argv[1], O_RDWR);
	if (fd < 0) {
		perror(argv[1]);
		return 1;
	}
	if (!strcmp(argv[2], "LIST"))
		return ctl_list(fd, argc > 3 ? argv[3] : NULL);
	if (!strcmp(argv[2], "SET") && argc > 4)
		return ctl_set(fd, argv[3], argv[4]);
	if (!strcmp(argv[2], "GET") && argc > 3)
		return ctl_get(fd, argv[3]);
	fprintf(stderr, "bad arguments\n");
	return 2;
}
