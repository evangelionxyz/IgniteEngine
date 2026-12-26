// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "index_buffer.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/profiler/profiler.hpp"

namespace ignite
{
    IndexBuffer::IndexBuffer(size_t size, const std::string &debugName, bool deviceLocal)
        : m_DeviceLocal(deviceLocal)
    {
        IGN_PROFILE_FUNCTION();
        m_Count = static_cast<uint32_t>(size) / sizeof(uint32_t);
        m_ByteSize = size;

        auto *deviceManager = DeviceManager::GetInstance();
        nri::Device *device = deviceManager->GetDevice();
        const auto &nri = deviceManager->GetCoreInterface();

        nri::BufferDesc desc = {};
        desc.size = size;
        desc.usage = nri::BufferUsageBits::INDEX;

        nri::Result result = nri::Result::FAILURE;
        if (m_DeviceLocal)
        {
            result = nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, desc, m_Handle);
            if (result != nri::Result::SUCCESS || !m_Handle)
            {
                m_DeviceLocal = false;
            }
        }
        if (!m_DeviceLocal)
        {
            result = nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE_UPLOAD, 1.0f, desc, m_Handle);
            if (result != nri::Result::SUCCESS || !m_Handle)
            {
                result = nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, desc, m_Handle);
            }
        }
        LOG_ASSERT(result == nri::Result::SUCCESS && m_Handle, "[Index Buffer] Failed to create handle!");
        if (m_Handle)
        {
            nri.SetDebugName((nri::Object*)m_Handle, debugName.c_str());
            IGN_PROFILE_ALLOC_N(m_Handle, size, "GPU Index Buffer");
            Renderer::Stats.gpuIndexBufferBytes += size;
            if (!m_DeviceLocal)
            {
                m_MappedMemory = static_cast<uint8_t *>(nri.MapBuffer(*m_Handle, 0, size));
            }
        }
    }

    IndexBuffer::~IndexBuffer()
    {
        if (m_Handle)
        {
            IGN_PROFILE_FREE_N(m_Handle, "GPU Index Buffer");
            Renderer::Stats.gpuIndexBufferBytes -= m_ByteSize;
            auto *deviceManager = DeviceManager::GetInstance();
            if (deviceManager)
            {
                if (m_MappedMemory)
                {
                    deviceManager->GetCoreInterface().UnmapBuffer(*m_Handle);
                    m_MappedMemory = nullptr;
                }
                deviceManager->GetCoreInterface().DestroyBuffer(m_Handle);
            }
            m_Handle = nullptr;
        }
    }

    void IndexBuffer::SetData(const void *data, size_t dataSize, size_t offset) const
    {
        if (!m_Handle || !data || dataSize == 0 || offset + dataSize > m_ByteSize) return;
        LOG_ASSERT(!m_DeviceLocal, "[Index Buffer] Device-local buffer requires SetData(cmd, ...) for staging upload!");
        if (m_DeviceLocal) return;

        if (m_MappedMemory)
        {
            std::memcpy(m_MappedMemory + offset, data, dataSize);
            return;
        }

        auto *deviceManager = DeviceManager::GetInstance();
        const auto &nri = deviceManager->GetCoreInterface();
        void *mapped = nri.MapBuffer(*m_Handle, offset, dataSize);
        if (mapped)
        {
            memcpy(mapped, data, dataSize);
            nri.UnmapBuffer(*m_Handle);
        }
    }

    void IndexBuffer::SetData(nri::CommandBuffer *cmd, const void *data, size_t dataSize, size_t offset) const
    {
        if (!m_Handle || !data || dataSize == 0 || offset + dataSize > m_ByteSize) return;

        if (!m_DeviceLocal)
        {
            SetData(data, dataSize, offset);
            return;
        }

        LOG_ASSERT(cmd != nullptr, "[Index Buffer] Device-local upload requires a valid command buffer!");
        if (!cmd) return;

        auto *deviceManager = DeviceManager::GetInstance();
        nri::Device *device = deviceManager->GetDevice();
        const auto &nri = deviceManager->GetCoreInterface();

        nri::BufferDesc stagingDesc = {};
        stagingDesc.size = dataSize;
        stagingDesc.usage = nri::BufferUsageBits::NONE;

        nri::Buffer *staging = nullptr;
        const nri::Result res = nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, stagingDesc, staging);
        if (res != nri::Result::SUCCESS || !staging)
        {
            LOG_ERROR("[Index Buffer] Failed to create staging buffer ({} bytes)", dataSize);
            return;
        }

        if (void *mapped = nri.MapBuffer(*staging, 0, dataSize))
        {
            std::memcpy(mapped, data, dataSize);
            nri.UnmapBuffer(*staging);
        }

        nri::BufferBarrierDesc preBarrier = {};
        preBarrier.buffer = m_Handle;
        preBarrier.before = { nri::AccessBits::NONE, nri::StageBits::NONE };
        preBarrier.after = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
        nri::BarrierDesc preDesc = {};
        preDesc.buffers = &preBarrier;
        preDesc.bufferNum = 1;
        nri.CmdBarrier(*cmd, preDesc);

        nri.CmdCopyBuffer(*cmd, *m_Handle, offset, *staging, 0, dataSize);

        nri::BufferBarrierDesc postBarrier = {};
        postBarrier.buffer = m_Handle;
        postBarrier.before = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
        postBarrier.after = { nri::AccessBits::INDEX_BUFFER, nri::StageBits::INDEX_INPUT };
        nri::BarrierDesc postDesc = {};
        postDesc.buffers = &postBarrier;
        postDesc.bufferNum = 1;
        nri.CmdBarrier(*cmd, postDesc);

        Texture::RetireStagingBuffer(staging);
    }

    Ref<IndexBuffer> IndexBuffer::Create(size_t size, const std::string &debugName, bool deviceLocal)
    {
        return CreateRef<IndexBuffer>(size, debugName, deviceLocal);
    }
}
