#include <renderer/gpu/gpu_context.hpp>

#include <ranges>
#include <iostream>
#include <cstring>
#include <stdexcept>

namespace
{
  const std::vector<char const *> validationLayers = {
      "VK_LAYER_KHRONOS_validation",
  };

  const std::vector<const char *> requiredDeviceExtension = {
      vk::KHRSwapchainExtensionName,
  };

  vk::SampleCountFlagBits selectMsaaSamples(vk::raii::PhysicalDevice const &physicalDevice)
  {
    vk::PhysicalDeviceLimits limits = physicalDevice.getProperties().limits;
    vk::SampleCountFlags counts = limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts & limits.sampledImageDepthSampleCounts;

    if (counts & vk::SampleCountFlagBits::e4)
      return vk::SampleCountFlagBits::e4;
    if (counts & vk::SampleCountFlagBits::e2)
      return vk::SampleCountFlagBits::e2;

    return vk::SampleCountFlagBits::e1;
  }
}

GpuContext::GpuContext(Window &win)
    : window(win),
      instance(createInstance()),
      debugMessenger(createDebugMessenger()),
      surface(createSurface()),
      physicalDevice(pickPhysicalDevice()),
      msaaSamples(selectMsaaSamples(physicalDevice)),
      queueIndex(pickQueueFamilyIndex()),
      transferQueueIndex(pickTransferQueueFamilyIndex()),
      transferQueueSlot(pickTransferQueueSlot()),
      device(createDevice()),
      queue(createQueue()),
      transferQueue(createTransferQueue()) {}

vk::raii::Instance GpuContext::createInstance()
{
  constexpr vk::ApplicationInfo appInfo{
      .pApplicationName = "Vixy",
      .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
      .pEngineName = "Vixy",
      .engineVersion = VK_MAKE_VERSION(1, 0, 0),
      .apiVersion = vk::ApiVersion14,
  };

  std::vector<char const *> requiredLayers;
  if (enableValidationLayers)
  {
    requiredLayers.assign(validationLayers.begin(), validationLayers.end());
  }

  auto layerProperties = context.enumerateInstanceLayerProperties();
  auto unsupportedLayerIt = std::ranges::find_if(
      requiredLayers,
      [&layerProperties](auto const &requiredLayer)
      {
        return std::ranges::none_of(
            layerProperties,
            [requiredLayer](auto const &layerProperty)
            { return strcmp(layerProperty.layerName, requiredLayer) == 0; });
      });
  if (unsupportedLayerIt != requiredLayers.end())
  {
    throw std::runtime_error("Required layer not supported: " + std::string(*unsupportedLayerIt));
  }

  auto requiredExtensions = getRequiredInstanceExtensions();

  auto extensionProperties = context.enumerateInstanceExtensionProperties();
  auto unsupportedPropertyIt =
      std::ranges::find_if(
          requiredExtensions,
          [&extensionProperties](auto const &requiredExtension)
          {
            return std::ranges::none_of(
                extensionProperties,
                [requiredExtension](auto const &extensionProperty)
                { return strcmp(extensionProperty.extensionName, requiredExtension) == 0; });
          });

  if (unsupportedPropertyIt != requiredExtensions.end())
  {
    throw std::runtime_error("Required extension not supported: " + std::string(*unsupportedPropertyIt));
  }

  requiredExtensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);

  vk::InstanceCreateInfo createInfo{
      .flags = vk::InstanceCreateFlagBits::eEnumeratePortabilityKHR,
      .pApplicationInfo = &appInfo,
      .enabledLayerCount = static_cast<uint32_t>(requiredLayers.size()),
      .ppEnabledLayerNames = requiredLayers.data(),
      .enabledExtensionCount = static_cast<uint32_t>(requiredExtensions.size()),
      .ppEnabledExtensionNames = requiredExtensions.data(),
  };

  return vk::raii::Instance(context, createInfo);
}

std::vector<const char *> GpuContext::getRequiredInstanceExtensions()
{
  uint32_t glfwExtensionCount = 0;
  auto glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);

  std::vector extensions(glfwExtensions, glfwExtensions + glfwExtensionCount);
  if (enableValidationLayers)
  {
    extensions.push_back(vk::EXTDebugUtilsExtensionName);
  }

  return extensions;
}

vk::raii::DebugUtilsMessengerEXT GpuContext::createDebugMessenger()
{
  if (!enableValidationLayers)
    return nullptr;

  vk::DebugUtilsMessageSeverityFlagsEXT severityFlags(vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                                                      vk::DebugUtilsMessageSeverityFlagBitsEXT::eError);
  vk::DebugUtilsMessageTypeFlagsEXT messageTypeFlags(
      vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral | vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance | vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation);
  vk::DebugUtilsMessengerCreateInfoEXT debugUtilsMessengerCreateInfoEXT{
      .messageSeverity = severityFlags,
      .messageType = messageTypeFlags,
      .pfnUserCallback = &debugCallback,
  };

  return instance.createDebugUtilsMessengerEXT(debugUtilsMessengerCreateInfoEXT);
}

VKAPI_ATTR vk::Bool32 VKAPI_CALL GpuContext::debugCallback(vk::DebugUtilsMessageSeverityFlagBitsEXT severity, vk::DebugUtilsMessageTypeFlagsEXT type, const vk::DebugUtilsMessengerCallbackDataEXT *pCallbackData, void *)
{
  if (severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eError || severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning)
  {
    std::cerr << "validation layer: type " << to_string(type) << " msg: " << pCallbackData->pMessage << std::endl;
  }

  return vk::False;
}

vk::raii::SurfaceKHR GpuContext::createSurface()
{
  VkSurfaceKHR _surface;

  if (glfwCreateWindowSurface(*instance, window.getGLFWWindowHandle(), nullptr, &_surface) != 0)
  {
    throw std::runtime_error("failed to create window surface!");
  }

  return vk::raii::SurfaceKHR(instance, _surface);
}

vk::raii::PhysicalDevice GpuContext::pickPhysicalDevice()
{
  std::vector<vk::raii::PhysicalDevice> physicalDevices = instance.enumeratePhysicalDevices();

  for (const auto &candidate : physicalDevices)
  {
    if (isDeviceSuitable(candidate))
    {
      return candidate;
    }
  }

  throw std::runtime_error("failed to find a suitable GPU!");
}

bool GpuContext::isDeviceSuitable(vk::raii::PhysicalDevice const &candidate)
{
  bool supportsVulkan1_3 = candidate.getProperties().apiVersion >= vk::ApiVersion13;

  auto queueFamilies = candidate.getQueueFamilyProperties();
  bool supportsGraphics = std::ranges::any_of(
      queueFamilies, [](auto const &qfp)
      { return !!(qfp.queueFlags & vk::QueueFlagBits::eGraphics); });

  auto availableDeviceExtensions = candidate.enumerateDeviceExtensionProperties();
  bool supportsAllRequiredExtensions =
      std::ranges::all_of(
          requiredDeviceExtension,
          [&availableDeviceExtensions](auto const &requiredDeviceExtension)
          {
            return std::ranges::any_of(
                availableDeviceExtensions,
                [requiredDeviceExtension](auto const &availableDeviceExtension)
                { return strcmp(availableDeviceExtension.extensionName, requiredDeviceExtension) == 0; });
          });

  auto features = candidate.template getFeatures2<
      vk::PhysicalDeviceFeatures2,
      vk::PhysicalDeviceVulkan11Features,
      vk::PhysicalDeviceVulkan12Features,
      vk::PhysicalDeviceVulkan13Features>();
  bool supportsRequiredFeatures =
      features.template get<vk::PhysicalDeviceFeatures2>().features.sampleRateShading &&
      features.template get<vk::PhysicalDeviceFeatures2>().features.multiDrawIndirect &&
      features.template get<vk::PhysicalDeviceFeatures2>().features.drawIndirectFirstInstance &&
      features.template get<vk::PhysicalDeviceFeatures2>().features.shaderStorageImageArrayDynamicIndexing &&
      features.template get<vk::PhysicalDeviceVulkan11Features>().shaderDrawParameters &&
      features.template get<vk::PhysicalDeviceVulkan12Features>().drawIndirectCount &&
      features.template get<vk::PhysicalDeviceVulkan12Features>().shaderSampledImageArrayNonUniformIndexing &&
      features.template get<vk::PhysicalDeviceVulkan12Features>().descriptorBindingPartiallyBound &&
      features.template get<vk::PhysicalDeviceVulkan13Features>().synchronization2 &&
      features.template get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering;

  bool supportsMultisampling = selectMsaaSamples(candidate) != vk::SampleCountFlagBits::e1;

  return supportsVulkan1_3 && supportsGraphics && supportsAllRequiredExtensions &&
         supportsRequiredFeatures && supportsMultisampling;
}

uint32_t GpuContext::pickQueueFamilyIndex()
{
  std::vector<vk::QueueFamilyProperties> queueFamilyProperties = physicalDevice.getQueueFamilyProperties();

  for (uint32_t qfpIndex = 0; qfpIndex < queueFamilyProperties.size(); ++qfpIndex)
  {
    if (
        queueFamilyProperties[qfpIndex].queueFlags & vk::QueueFlagBits::eGraphics &&
        queueFamilyProperties[qfpIndex].queueFlags & vk::QueueFlagBits::eCompute &&
        physicalDevice.getSurfaceSupportKHR(qfpIndex, *surface))
    {
      return qfpIndex;
      break;
    }
  }

  throw std::runtime_error("Could not find a queue for graphics and present -> terminating");
}

uint32_t GpuContext::pickTransferQueueFamilyIndex()
{
  std::vector<vk::QueueFamilyProperties> queueFamilyProperties = physicalDevice.getQueueFamilyProperties();

  constexpr vk::QueueFlags transferCapable = vk::QueueFlagBits::eTransfer | vk::QueueFlagBits::eGraphics | vk::QueueFlagBits::eCompute;
  constexpr vk::QueueFlags generalPurpose = vk::QueueFlagBits::eGraphics | vk::QueueFlagBits::eCompute;

  uint32_t fallbackIndex = queueIndex;
  for (uint32_t qfpIndex = 0; qfpIndex < queueFamilyProperties.size(); ++qfpIndex)
  {
    vk::QueueFlags flags = queueFamilyProperties[qfpIndex].queueFlags;
    if (qfpIndex == queueIndex || !(flags & transferCapable))
      continue;

    if (!(flags & generalPurpose))
      return qfpIndex;

    if (fallbackIndex == queueIndex)
      fallbackIndex = qfpIndex;
  }

  return fallbackIndex;
}

uint32_t GpuContext::pickTransferQueueSlot()
{
  if (transferQueueIndex != queueIndex)
    return 0;

  return physicalDevice.getQueueFamilyProperties()[queueIndex].queueCount > 1 ? 1 : 0;
}

vk::raii::Device GpuContext::createDevice()
{
  vk::StructureChain<
      vk::PhysicalDeviceFeatures2,
      vk::PhysicalDeviceVulkan11Features,
      vk::PhysicalDeviceVulkan12Features,
      vk::PhysicalDeviceVulkan13Features>
      featureChain = {
          {.features = {
               .sampleRateShading = true,
               .multiDrawIndirect = true,
               .drawIndirectFirstInstance = true,
               .shaderStorageImageArrayDynamicIndexing = true,
           }},
          {.shaderDrawParameters = true},
          {
              .drawIndirectCount = true,
              .shaderSampledImageArrayNonUniformIndexing = true,
              .descriptorBindingPartiallyBound = true,
          },
          {.synchronization2 = true, .dynamicRendering = true},
      };

  std::array<float, 2> priorities{0.5f, 0.4f};
  std::vector<vk::DeviceQueueCreateInfo> queueInfos;
  if (transferQueueIndex != queueIndex)
  {
    queueInfos.push_back({.queueFamilyIndex = queueIndex, .queueCount = 1, .pQueuePriorities = &priorities[0]});
    queueInfos.push_back({.queueFamilyIndex = transferQueueIndex, .queueCount = 1, .pQueuePriorities = &priorities[1]});
  }
  else
  {
    queueInfos.push_back({.queueFamilyIndex = queueIndex, .queueCount = transferQueueSlot + 1, .pQueuePriorities = priorities.data()});
  }

  vk::DeviceCreateInfo deviceCreateInfo{
      .pNext = &featureChain.get<vk::PhysicalDeviceFeatures2>(),
      .queueCreateInfoCount = static_cast<uint32_t>(queueInfos.size()),
      .pQueueCreateInfos = queueInfos.data(),
      .enabledExtensionCount = static_cast<uint32_t>(requiredDeviceExtension.size()),
      .ppEnabledExtensionNames = requiredDeviceExtension.data(),
  };

  return vk::raii::Device(physicalDevice, deviceCreateInfo);
}

vk::raii::Queue GpuContext::createQueue()
{
  return vk::raii::Queue(device, queueIndex, 0);
}

vk::raii::Queue GpuContext::createTransferQueue()
{
  return vk::raii::Queue(device, transferQueueIndex, transferQueueSlot);
}

std::mutex &GpuContext::getTransferQueueMutex()
{
  return sharesQueue() ? queueMutex : transferQueueMutex;
}

void GpuContext::waitIdle()
{
  if (sharesQueue())
  {
    std::lock_guard lock(queueMutex);
    device.waitIdle();
    return;
  }

  std::scoped_lock lock(queueMutex, transferQueueMutex);
  device.waitIdle();
}
