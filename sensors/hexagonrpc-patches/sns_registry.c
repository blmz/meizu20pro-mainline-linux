#include <endian.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <libhexagonrpc/error.h>
#include <libhexagonrpc/hexagonrpc.h>
#include "listener.h"
#include "sns_registry.h"

#define SNS_PROPERTY_VALUE_MAX 92

static const char property0[] = "persist.vendor.sensors.enable.property";
static const char property1[] = "persist.vendor.sensors.enable.property1";

static int property_is_allowed(const void *name, size_t len)
{
	return (len == sizeof(property0) && !memcmp(name, property0, len))
	    || (len == sizeof(property1) && !memcmp(name, property1, len));
}

static uint32_t sns_registry_get_property(void *data,
					  const struct fastrpc_io_buffer *inbufs,
					  struct fastrpc_io_buffer *outbufs)
{
	const uint32_t *first_in = inbufs[0].p;
	size_t prop_name_len;
	size_t prop_value_len;

	(void) data;
	memset(outbufs[0].p, 0, outbufs[0].s);

	if (inbufs[0].s != 2 * sizeof(uint32_t))
		return AEE_EBADPARM;

	prop_name_len = le32toh(first_in[0]);
	prop_value_len = le32toh(first_in[1]);

	if (prop_name_len != inbufs[1].s
	 || prop_value_len != outbufs[0].s
	 || prop_name_len == 0
	 || ((const char *) inbufs[1].p)[prop_name_len - 1] != '\0')
		return AEE_EBADPARM;

	if (prop_value_len < SNS_PROPERTY_VALUE_MAX)
		return AEE_EBUFFERTOOSMALL;

	if (!property_is_allowed(inbufs[1].p, prop_name_len)) {
		fprintf(stderr, "sns_registry rejected property: %s\n",
			(const char *) inbufs[1].p);
		return AEE_EUNSUPPORTED;
	}

	return 0;
}

static struct hrpc_arg_def_interp4 sns_registry_get_property_args[] = {
	{ HRPC_ARG_BLOB_SEQ, sizeof(char) },
	{ HRPC_ARG_OUT_BLOB_SEQ, sizeof(char) },
};

static const struct hrpc_method_def_interp4 sns_registry_get_property_def = {
	.msg_id = 0,
	.n_args = HRPC_ARRAY_SIZE(sns_registry_get_property_args),
	.args = sns_registry_get_property_args,
	.n_inner_types = 0,
	.inner_types = NULL,
};

static const struct fastrpc_function_impl sns_registry_procs[] = {
	{
		.def = &sns_registry_get_property_def,
		.impl = sns_registry_get_property,
	},
};

const struct fastrpc_interface sns_registry_interface = {
	.name = "sns_registry",
	.n_procs = sizeof(sns_registry_procs) / sizeof(sns_registry_procs[0]),
	.procs = sns_registry_procs,
};
