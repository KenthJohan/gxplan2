/* Each count token addresses its own complete, independently bounded interval. */
enum { GROUPS = 4,
	DRAWS     = 3,
	INSTANCES = 2,
	MESHES    = GROUPS * DRAWS,
	EXTENT    = 32,
	SLOTS     = 2 };

typedef struct {
	uint32_t sequences, draws[GROUPS], reverse, epoch;
} Request;
_Static_assert(sizeof(Request) == 28, "per-slot request");

typedef struct {
	VkDeviceAddress arguments, vertices, indices;
	uint32_t        select;
} Inputs;
_Static_assert(offsetof(Inputs, select) == 24, "producer push constants");

typedef struct {
	uint32_t sequences, overflow;
	uint32_t draws[GROUPS], excess[GROUPS];
} Counts;
_Static_assert(sizeof(Counts) == 40, "GPU count and overflow capture");

typedef struct {
	VkCommandBuffer            prepare, render;
	VkFence                    prepared, complete;
	Buffer                     request, counts, tokens, arguments, records, pixels, scratch;
	Image                      target;
	VkDescriptorSet            producer, graphics[3];
	VkGeneratedCommandsInfoEXT info;
	uint32_t                   pending;
} Slot;
