/*
 * Growable vertex/index handle pools for bgfx.
 * Chunked object tables keep existing element addresses stable while the
 * render thread indexes buffers by handle.idx.
 */

#ifndef BGFX_HANDLE_POOL_H_HEADER_GUARD
#define BGFX_HANDLE_POOL_H_HEADER_GUARD

#include <bx/handlealloc.h>

	static constexpr uint16_t kHandlePoolMaxHandles = UINT16_MAX;

	class GrowableHandleAlloc
	{
	public:
		GrowableHandleAlloc()
			: m_alloc(NULL)
		{
		}

		~GrowableHandleAlloc()
		{
			shutdown();
		}

		void init(uint16_t _initialMax)
		{
			if (NULL != m_alloc)
			{
				return;
			}

			const uint16_t initialMax = 0 == _initialMax ? uint16_t(1) : _initialMax;
			m_alloc = bx::createHandleAlloc(g_allocator, initialMax);
		}

		void shutdown()
		{
			if (NULL != m_alloc)
			{
				bx::destroyHandleAlloc(g_allocator, m_alloc);
				m_alloc = NULL;
			}
		}

		uint16_t alloc()
		{
			ensureInit();

			uint16_t handle = m_alloc->alloc();
			if (bx::kInvalidHandle != handle)
			{
				return handle;
			}

			if (!grow() )
			{
				return bx::kInvalidHandle;
			}

			return m_alloc->alloc();
		}

		bool isValid(uint16_t _handle) const
		{
			return NULL != m_alloc
				&& bx::kInvalidHandle != _handle
				&& _handle < m_alloc->getMaxHandles()
				&& m_alloc->isValid(_handle)
				;
		}

		void free(uint16_t _handle)
		{
			m_alloc->free(_handle);
		}

		const uint16_t* getHandles() const
		{
			return m_alloc->getHandles();
		}

		uint16_t getHandleAt(uint16_t _at) const
		{
			return m_alloc->getHandleAt(_at);
		}

		uint16_t getNumHandles() const
		{
			return NULL != m_alloc ? m_alloc->getNumHandles() : uint16_t(0);
		}

		uint16_t getMaxHandles() const
		{
			return NULL != m_alloc ? m_alloc->getMaxHandles() : uint16_t(0);
		}

		void reset()
		{
			if (NULL != m_alloc)
			{
				m_alloc->reset();
			}
		}

	private:
		void ensureInit()
		{
			if (NULL == m_alloc)
			{
				init(1);
			}
		}

		bool grow()
		{
			const uint16_t oldMax = m_alloc->getMaxHandles();
			if (oldMax >= kHandlePoolMaxHandles)
			{
				return false;
			}

			uint32_t newMax = uint32_t(oldMax) * 2u;
			if (newMax > kHandlePoolMaxHandles)
			{
				newMax = kHandlePoolMaxHandles;
			}

			bx::HandleAlloc* grown = bx::createHandleAlloc(g_allocator, uint16_t(newMax) );
			m_alloc->copyTo(grown);
			bx::destroyHandleAlloc(g_allocator, m_alloc);
			m_alloc = grown;

			BX_TRACE("Grew handle pool from %d to %d.", oldMax, uint16_t(newMax) );
			return true;
		}

		bx::HandleAlloc* m_alloc;
	};

	template <typename Ty, uint16_t ChunkShiftT = 10>
	class GrowableHandleArray
	{
	public:
		static constexpr uint16_t kChunkShift = ChunkShiftT;
		static constexpr uint16_t kChunkSize  = uint16_t(1u << ChunkShiftT);
		static constexpr uint16_t kChunkMask  = uint16_t(kChunkSize - 1u);
		static constexpr uint16_t kMaxChunks  = uint16_t(64);

		GrowableHandleArray()
			: m_capacity(0)
		{
			for (uint16_t ii = 0; ii < kMaxChunks; ++ii)
			{
				m_chunks[ii] = NULL;
			}
		}

		~GrowableHandleArray()
		{
			reset();
		}

		GrowableHandleArray(const GrowableHandleArray&) = delete;
		GrowableHandleArray& operator=(const GrowableHandleArray&) = delete;

		void ensure(uint32_t _count)
		{
			if (_count <= m_capacity)
			{
				return;
			}

			uint32_t needed = _count;
			if (needed > uint32_t(kHandlePoolMaxHandles) + 1u)
			{
				needed = uint32_t(kHandlePoolMaxHandles) + 1u;
			}

			while (m_capacity < needed)
			{
				const uint16_t chunkIdx = uint16_t(m_capacity >> kChunkShift);
				BX_ASSERT(chunkIdx < kMaxChunks, "Handle array exceeded chunk table.");
				BX_ASSERT(NULL == m_chunks[chunkIdx], "Handle array chunk already allocated.");

				Ty* chunk = (Ty*)bx::alignedAlloc(g_allocator, sizeof(Ty) * kChunkSize, BX_ALIGNOF(Ty) );
				for (uint16_t ii = 0; ii < kChunkSize; ++ii)
				{
					BX_PLACEMENT_NEW(&chunk[ii], Ty);
				}

				m_chunks[chunkIdx] = chunk;
				m_capacity += kChunkSize;
			}
		}

		void reset()
		{
			const uint16_t numChunks = uint16_t( (m_capacity + kChunkMask) >> kChunkShift);
			for (uint16_t chunkIdx = 0; chunkIdx < numChunks; ++chunkIdx)
			{
				Ty* chunk = m_chunks[chunkIdx];
				if (NULL == chunk)
				{
					continue;
				}

				for (uint16_t ii = 0; ii < kChunkSize; ++ii)
				{
					chunk[ii].~Ty();
				}

				bx::alignedFree(g_allocator, chunk, BX_ALIGNOF(Ty) );
				m_chunks[chunkIdx] = NULL;
			}

			m_capacity = 0;
		}

		Ty& operator[](uint16_t _idx)
		{
			if (uint32_t(_idx) >= m_capacity)
			{
				ensure(uint32_t(_idx) + 1u);
			}

			return m_chunks[_idx >> kChunkShift][_idx & kChunkMask];
		}

		const Ty& operator[](uint16_t _idx) const
		{
			BX_ASSERT(uint32_t(_idx) < m_capacity, "Handle array index %d is past capacity %d.", _idx, m_capacity);
			return m_chunks[_idx >> kChunkShift][_idx & kChunkMask];
		}

		uint32_t getCapacity() const
		{
			return m_capacity;
		}

	private:
		Ty* m_chunks[kMaxChunks];
		uint32_t m_capacity;
	};

#endif // BGFX_HANDLE_POOL_H_HEADER_GUARD
