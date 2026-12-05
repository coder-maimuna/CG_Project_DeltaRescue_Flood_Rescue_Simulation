
#version 330 core

layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

// Sun's view-projection, used for shadow mapping
uniform mat4 lightSpaceMatrix;

out vec3 WorldPosition;
out vec3 LocalPosition;
out vec3 Normal;
out vec4 LightSpacePosition;

void main()
{
    vec4 worldPos = model * vec4(aPos, 1.0);

    WorldPosition = worldPos.xyz;
    LocalPosition = aPos;

    // Correct for non-uniform scaling
    Normal = normalize(mat3(transpose(inverse(model))) * aNormal);

    // Normal-offset the shadow lookup position to avoid shadow acne
    LightSpacePosition = lightSpaceMatrix
                       * vec4(worldPos.xyz + Normal * 0.045, 1.0);

    gl_Position = projection * view * worldPos;
}
