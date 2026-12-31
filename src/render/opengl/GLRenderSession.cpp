#include "GLRenderSession.h"
#include "GLAccelerationStructure.h"
#include "GLBuffer.h"
#include "GLCall.h"
#include "GLDevice.h"
#include "GLProgram.h"
#include "GLStream.h"
#include "GLTarget.h"
#include "GLTexture.h"
#include "render/RenderSessionBase_CommandQueue.h"
#include <functional>
#include <type_traits>

struct GLRenderSession::CommandQueue
{
    using Call = GLCall;
    using Texture = GLTexture;
    GLContext &context;
    std::map<ItemId, GLTexture> textures;
    std::map<ItemId, GLBuffer> buffers;
    std::map<ItemId, GLProgram> programs;
    std::map<ItemId, GLTarget> targets;
    std::map<ItemId, GLStream> vertexStreams;
    std::map<ItemId, GLGeometrySet> geometrySets;
    std::map<ItemId, GLAccelerationStructure> accelerationStructures;
    std::map<SoundBufferKey, GLBuffer> soundBuffers;
    std::map<AudioTextureKey, GLTexture> audioTextures;
    std::map<ItemId, std::deque<GLTexture>> textureHistory;
    std::map<ItemId, std::deque<GLBuffer>> bufferHistory;
    Commands commands;
    std::vector<GLProgram> failedPrograms;

    void addTextureSwap(GLTexture *, GLTexture *) { }
    void prepareTextureSwaps() { }
};

GLRenderSession::GLRenderSession(RendererPtr renderer)
    : RenderSessionBase(std::move(renderer))
{
}

GLRenderSession::~GLRenderSession()
{
    releaseResources();
}

void GLRenderSession::createCommandQueue()
{
    Q_ASSERT(!mPrevCommandQueue);
    mPrevCommandQueue.swap(mCommandQueue);
    auto &gl = renderer().device<GLDevice>().gl();
    mCommandQueue = std::make_unique<CommandQueue>(CommandQueue{ gl });
}

bool GLRenderSession::beginTimeQuery(size_t index)
{
    if (index == mTimeQueries.size() && !mTimeQueries.emplace_back().create()) {
        mTimeQueries.pop_back();
        return false;
    }
    mTimeQueries[index].begin();
    return true;
}

void GLRenderSession::endTimeQuery(size_t index)
{
    mTimeQueries[index].end();
}

void GLRenderSession::render()
{
    if (prepareCommandQueue()) {
        createCommandQueue();
        buildCommandQueue<GLRenderSession>(*mCommandQueue);
    }
    Q_ASSERT(mCommandQueue);

    auto &gl = renderer().device<GLDevice>().gl();

    Q_ASSERT(glGetError() == GL_NO_ERROR);
    auto vaoBinder = gl.bindVertexArrayObject();

    gl.glEnable(GL_FRAMEBUFFER_SRGB);
    gl.glEnable(GL_PROGRAM_POINT_SIZE);
    gl.glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    gl.glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);

    if (mPrevCommandQueue) {
        reuseUnmodifiedItems(*mCommandQueue, *mPrevCommandQueue);
        mPrevCommandQueue.reset();
    }

    executeCommands(mCommandQueue->commands);
    Q_ASSERT(glGetError() == GL_NO_ERROR);

    beginDownloadModifiedResources(*mCommandQueue);
    Q_ASSERT(glGetError() == GL_NO_ERROR);

    for (auto i = size_t{}; i < timeQueryCount(); ++i)
        setTimeQueryResult(i, mTimeQueries[i].waitForResult() * 1e-9);
    Q_ASSERT(glGetError() == GL_NO_ERROR);

    gl.glFinish();
    Q_ASSERT(glGetError() == GL_NO_ERROR);
}

void GLRenderSession::finish()
{
    if (mCommandQueue)
        finishCommandQueue(*mCommandQueue);

    RenderSessionBase::finish();
}

void GLRenderSession::release()
{
    mTimeQueries.clear();
    mCommandQueue.reset();
    mPrevCommandQueue.reset();

    RenderSessionBase::release();
}

quint64 GLRenderSession::getTextureHandle(ItemId itemId)
{
    if (!mCommandQueue)
        createCommandQueue();

    const auto addTextureOnce = [&](ItemId textureId) {
        return addOnce(mCommandQueue->textures,
            sessionModelCopy().findItem<Texture>(textureId), *this);
    };

    if (auto texture = addTextureOnce(itemId)) {
        addUsedItems(texture->usedItems());
        return texture->obtainBindlessHandle(mCommandQueue->context);
    }
    return 0;
}
