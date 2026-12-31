/* One independently inspected view. All word ranges use the 9.5 run ABI. */
enum {
	CANDIDATES    = 10000,
	SIDE          = 256,
	BLOCK         = 128,
	BLOCKS        = (CANDIDATES + BLOCK - 1) / BLOCK,
	BASE          = 4,
	PIPELINE      = 1,
	GEOMETRY      = 2,
	SWAP_PIPELINE = 1,
	SWAP_VERTEX   = 2,
	SWAP_INDEX    = 3
};
typedef struct {
	uint32_t scene, view, width, meshes, capacity;
	bool     counted;
} Scene;
typedef struct {
	uint32_t                    state, group_size, groups, max_draws, stride;
	VkIndirectCommandsLayoutEXT commands;
} Plan;

/* Immutable CPU partition for the resident scene. Offsets are in slots. */
typedef struct {
	uint32_t slot, capacity, pipeline, bank;
} Group;

typedef struct {
	VkBuffer        handle;
	VkDeviceMemory  memory;
	VkDeviceSize    size, allocated;
	VkDeviceAddress address;
	uint32_t        memory_type;
	void           *mapped;
} Buffer;
typedef struct {
	VkImage        image;
	VkImageView    view;
	VkDeviceMemory memory;
	VkDeviceSize   allocated;
} Image;

typedef struct {
	VkDeviceAddress arguments, vertices, indices;
	uint32_t        state, candidates, group_size, width, meshes, counted;
	uint32_t        stride_words, swap, left;
} Parameters;
_Static_assert(sizeof(VkDrawIndexedIndirectCommand) == 20 && sizeof(VkDrawIndirectCountIndirectCommandEXT) == 16, "indexed commands");
_Static_assert(offsetof(Parameters, left) == 56, "sequence shader push constants");

typedef struct {
	Buffer          objects, camera, mask, raw, flags, records;
	Buffer          ranges[2], base, vertices, indices, grouped;
	VkDescriptorSet compute[4][3], graphics[3];
} View;

typedef struct {
	VkPipeline                handles[2];
	VkIndirectExecutionSetEXT set;
} Graphics;

/* Per ordinary call, including calls whose entire argument span is empty. */
typedef struct {
	VkDeviceAddress arguments, count, vertices, indices;
	uint32_t        pipeline, capacity;
} Call;
_Static_assert(sizeof(Call) == 40, "capture format");
