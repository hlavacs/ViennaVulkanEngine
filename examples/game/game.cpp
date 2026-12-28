
#include <iostream>
#include <utility>
#include <format>
#include "VHInclude.h"
#include "VEInclude.h"

class MyGame : public vve::System {

        enum class State : int {
            STATE_RUNNING,
            STATE_DEAD
        };

        const float c_max_time = 35.0f;
        const int c_field_size = 50;
        const int c_number_cubes = 10;

        int nextRandom() {
            return rand() % (c_field_size) - c_field_size/2;
        }

    public:
        MyGame( vve::Engine& engine ) : vve::System("MyGame", engine ) {
    
            m_engine.RegisterCallbacks( { 
                {this,      0, "LOAD_LEVEL", [this](Message& message){ return OnLoadLevel(message);} },
                {this,  10000, "UPDATE", [this](Message& message){ return OnUpdate(message);} },
                {this, -10000, "RECORD_NEXT_FRAME", [this](Message& message){ return OnRecordNextFrame(message);} }
            } );
            m_engine.SetVolume(m_volume);
        };
        
        ~MyGame() {};

        void GetCamera() {
            if(m_cameraHandle.IsValid() == false) { 
                auto [handle, camera, parent] = *m_registry.GetView<vecs::Handle, vve::Camera&, vve::ParentHandle>().begin(); 
                m_cameraHandle = handle;
                m_cameraNodeHandle = parent;
            };
        }

        //inline static std::string test_scene_gltf{ "assets/shader_room_gltf/test_scene.gltf" };
        inline static std::string test_scene_gltf{ "assets/sponza/sponza.gltf" };
        inline static std::string test_scene_penetrationTest_gltf{ "assets/light_penetration/light_penetration.gltf" };


        bool OnLoadLevel( Message message ) {
            auto msg = message.template GetData<vve::System::MsgLoadLevel>();	
            std::cout << "Loading level: " << msg.m_level << std::endl;
            std::string level = std::string("Level: ") + msg.m_level;

            // ----------------- Load Plane -----------------
            /*
			m_engine.LoadScene( vve::Filename{plane_obj}, aiProcess_FlipWindingOrder);

            m_engine.CreateObject(vve::Name{},
                vve::ParentHandle{},
                vve::MeshName{ plane_mesh },
                vve::MaterialName{ plane_material },
                vve::TextureName{ plane_txt },
                vve::Position{ vec3_t{0.0f, 0.0f, 0.0f} },
                vve::Rotation{ mat4_t{glm::rotate(glm::mat4(1.0f), 3.14152f / 2.0f, glm::vec3(1.0f,0.0f,0.0f))} },
                vve::Scale{ vec3_t{1000.0f, 1000.0f, 1000.0f} },
                vve::UVScale{ vec2_t{1000.0f, 1000.0f} });

            // ----------------- Load Cube -----------------

			m_handleCube = m_engine.CreateScene(vve::Name{}, vve::ParentHandle{}, vve::Filename{cube_obj}, aiProcess_FlipWindingOrder, 
												vve::Position{{nextRandom(), nextRandom(), 0.5f}}, vve::Rotation{mat3_t{1.0f}}, vve::Scale{vec3_t{1.0f}});

            m_engine.CreateVRTSphereLight(vve::Name{}, vve::ParentHandle{}, vec3_t{ 5000.0f }, 4.0f, vve::Position{ {0.0f,0.0f,20.0f} });
            */

            //m_engine.PlaySound(vve::Filename{ "assets/sounds/dance.mp3" }, -1, 50);
            m_engine.SetVolume(m_volume);


            //The bounding box for the morton code generation is curreently hardcoded, changing the scene requires changing the morton code! 
            m_engine.CreateScene(vve::Name{}, vve::ParentHandle{}, vve::Filename{ test_scene_gltf }, aiProcess_FlipWindingOrder, vve::Position{ {0.0,0.0,0.0} }, vve::Rotation{ mat3_t{1.0f} }, vve::Scale{ vec3_t{1.0f} });
            //m_engine.CreateScene(vve::Name{}, vve::ParentHandle{}, vve::Filename{ test_scene_penetrationTest_gltf }, aiProcess_FlipWindingOrder, vve::Position{ {0.0,0.0,0.0} }, vve::Rotation{ mat3_t{1.0f} }, vve::Scale{ vec3_t{1.0f} });

            
            m_engine.CreateVRTSphereLight(vve::Name{}, vve::ParentHandle{}, vec3_t{ 2000.0f }, 0.5f, vve::Position{ {7.44097f,-0.608485f,4.85042f} });
            m_engine.CreateVRTSphereLight(vve::Name{}, vve::ParentHandle{}, vec3_t{ 2000.0f }, 0.5f, vve::Position{ {-5.81945f,0.797917f,2.57471f} });

            //m_engine.CreateVRTSphereLight(vve::Name{}, vve::ParentHandle{}, vec3_t{ 2000.0f }, 0.001f, vve::Position{ {4.50462,3.30285 ,1.16441} });

            std::mt19937 rng(2);

            std::uniform_real_distribution<float> distX(-11.0f, 9.8f);
            std::uniform_real_distribution<float> distY(-1.15f, 4.95f);
            std::uniform_real_distribution<float> distZ(0.12f, 6.65f);

            
            /*
            for (int i = 0; i < 200; i++) {
                vec3_t pos{
                    distX(rng),
                    distY(rng),
                    distZ(rng)
                };

                m_engine.CreateVRTSphereLight(vve::Name{}, vve::ParentHandle{}, vec3_t{ 5.0f }, 0.1f, vve::Position{ pos });
            }
            */

            GetCamera();
            m_registry.Get<vve::Rotation&>(m_cameraHandle)() = mat3_t{ glm::rotate(mat4_t{1.0f}, 3.14152f/2.0f, vec3_t{1.0f, 0.0f, 0.0f}) };
            auto pos = m_registry.Get<vve::Position&>(m_cameraNodeHandle);
            pos() = vec3_t(0.0f, 0.0f, 0.5f);


            auto view = m_registry.GetView<vecs::Handle, vvh::VRTSettings&>();
            auto iterBegin = view.begin();
            auto iterEnd = view.end();
            if (!(iterBegin != iterEnd)) {
                m_renderSettingsHandle = m_registry.Insert(vvh::VRTSettings{});
                m_renderSettings = m_registry.Get<vvh::VRTSettings&>(m_renderSettingsHandle);
            }
            else {
                auto [handleV, stateV] = *iterBegin;
                m_renderSettingsHandle = handleV;
                m_renderSettings = stateV;
            }

            return false;
            
        };
    
        bool OnUpdate( Message& message ) {
            return false;
        }
    
        bool OnRecordNextFrame(Message message) { 

            if (ImGui::BeginCombo("RenderMethode", renderMethodeOptions[current_render_methode].c_str()))
            {
                for (int i = 0; i < renderMethodeOptions.size(); ++i)
                {
                    bool selected = (current_render_methode == i);

                    if (ImGui::Selectable(renderMethodeOptions[i].c_str(), selected))
                        current_render_methode = i;
                    // Do something immediately
                    switch (current_render_methode)
                    {
                    case 0:
                        m_renderSettings().methode = vvh::RenderMethode::PATHTRACING;
                        break;
                    case 1:
                        m_renderSettings().methode = vvh::RenderMethode::RESTIR;
                        break;
                    case 2:
                        m_renderSettings().methode = vvh::RenderMethode::RESTIRIR;
                        break;
                    case 3:
                        m_renderSettings().methode = vvh::RenderMethode::IRTESTING;
                        break;
                    case 4:
                        m_renderSettings().methode = vvh::RenderMethode::IR;
                        break;
                    case 5:
                        m_renderSettings().methode = vvh::RenderMethode::RESTIRIRNOREPLACMENT;
                        break;
                    }



                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }

                ImGui::EndCombo();
            }

            if (ImGui::BeginCombo("Illumination Domain", illuminationDomainOptions[current_illumination_domain].c_str()))
            {
                for (int i = 0; i < illuminationDomainOptions.size(); ++i)
                {
                    bool selected = (current_illumination_domain == i);

                    if (ImGui::Selectable(illuminationDomainOptions[i].c_str(), selected))
                        current_illumination_domain = i;
                    // Do something immediately
                    switch (current_illumination_domain)
                    {
                    case 0:
                        m_renderSettings().domain = vvh::IlluminationDomain::COMBINED;
                        break;
                    case 1:
                        m_renderSettings().domain = vvh::IlluminationDomain::DIRECT;
                        break;
                    case 2:
                        m_renderSettings().domain = vvh::IlluminationDomain::INDIRECT;
                        break;
                    }

                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }

                ImGui::EndCombo();
            }



            static int maxAccumulatedFrameCount = 5;

            if (ImGui::InputInt("Max Number of Accumulated Frames", &maxAccumulatedFrameCount))
            {
                m_renderSettings().maxAccumulatedFrames = maxAccumulatedFrameCount;
            }

            if (ImGui::Button("Refresh"))
            {
                m_renderSettings().refresh = true;
            }

            if (ImGui::Button("Render"))
            {
                m_renderSettings().refresh = true;
                m_renderSettings().startRender = true;
            }

            static int accumulatedFramesRender = 100;

            if (ImGui::InputInt("Number of accumulated frames for render", &accumulatedFramesRender))
            {
                m_renderSettings().accumulatedFramesRender = accumulatedFramesRender;
            }

            static int preRenderFrames = 50;

            if (ImGui::InputInt("Number of frames before starting render", &preRenderFrames))
            {
                m_renderSettings().preRenderFrames = preRenderFrames;
            }

            if (ImGui::Button("Jump To preset view"))
            {
                mat4_t rotation = mat4_t{ glm::rotate(mat4_t{ 1.0f }, 3.14152f / 2.0f, vec3_t{ 1.0f, 0.0f, 0.0f }) };
                rotation = glm::rotate(rotation, -3.14152f / 2.0f, vec3_t{ 0.0f, 1.0f, 0.0f });
                m_registry.Get<vve::Rotation&>(m_cameraHandle)() = mat3_t{ rotation };
                auto pos = m_registry.Get<vve::Position&>(m_cameraNodeHandle);
                pos() = vec3_t(-11.0f, 3.5f, 1.9f);
            }


            static bool useTemporalReuse = true;
            static bool useSpatialReuse = true;
            static bool useUnbiased = false;
            static bool useVisibilityUnbiased = true;
            static bool useVisibilityCandidate = true;
            static bool useVisibilityTemporal = true;
            static bool useScoreVisualization = false;
            static bool useReplacmentVisualization = false;
            static int candidateSamplesRestirDi = 32;
            static int spatialSamplesRestirDI = 4;
            static int spatialRadiusRestirDI = 16;

            static int spatialSamplesRestirGI = 4;
            static int spatialRadiusRestirGI = 16;

            static int candidateSamplesRestirIR = 32;
            static int spatialSamplesRestirIR = 4;
            static int spatialRadiusRestirIR = 16;

            static int directSampleCount = 10;
            static int indirectSampleCount = 10;

            if (m_renderSettings().methode == vvh::RenderMethode::PATHTRACING) {
                if (m_renderSettings().domain == vvh::IlluminationDomain::DIRECT || m_renderSettings().domain == vvh::IlluminationDomain::COMBINED) {
                    if (ImGui::InputInt("Numbers of samples for Direct Illumination", &directSampleCount))
                    {
                        m_renderSettings().directSampleCount = directSampleCount;
                    }
                }
                if (m_renderSettings().domain == vvh::IlluminationDomain::INDIRECT || m_renderSettings().domain == vvh::IlluminationDomain::COMBINED) {
                    if (ImGui::InputInt("Numbers of samples for Indirect Illumination", &indirectSampleCount))
                    {
                        m_renderSettings().indirectSampleCountForward = indirectSampleCount;
                    }
                }
            }


            if ((m_renderSettings().methode == vvh::RenderMethode::RESTIRIR)) {
                if (ImGui::BeginCombo("Replacment Method", replacmentMethodeOptions[current_replacment_method].c_str()))
                {
                    for (int i = 0; i < replacmentMethodeOptions.size(); ++i)
                    {
                        bool selected = (current_replacment_method == i);

                        if (ImGui::Selectable(replacmentMethodeOptions[i].c_str(), selected))
                            current_replacment_method = i;
                        // Do something immediately
                        switch (current_replacment_method)
                        {
                        case 0:
                            m_renderSettings().replacmentMethode = vvh::ReplacmentMethod::INTENSITY;
                            break;
                        case 1:
                            m_renderSettings().replacmentMethode = vvh::ReplacmentMethod::PIXELUSAGE;
                            break;
                        case 2:
                            m_renderSettings().replacmentMethode = vvh::ReplacmentMethod::MAXRADIANCE;
                            break;
                        case 3:
                            m_renderSettings().replacmentMethode = vvh::ReplacmentMethod::RANDOMREPLACMENT;
                            break;
                        case 4:
                            m_renderSettings().replacmentMethode = vvh::ReplacmentMethod::NOREPLACMENT;
                            break;
                        }

                        if (selected)
                            ImGui::SetItemDefaultFocus();
                    }

                    ImGui::EndCombo();
                }

                if (ImGui::Checkbox("Visualize Score", &useScoreVisualization))
                {
                    m_renderSettings().useScoreVisualization = useScoreVisualization;
                }
                if (ImGui::Checkbox("Visualize Replacment", &useReplacmentVisualization))
                {
                    m_renderSettings().useReplacmentVisualization = useReplacmentVisualization;
                }
            }
            



            if ((m_renderSettings().methode == vvh::RenderMethode::RESTIR || m_renderSettings().methode == vvh::RenderMethode::RESTIRIR)) {

                if (ImGui::Checkbox("Use Temporal Reuse", &useTemporalReuse))
                {
                    m_renderSettings().useTemporalReuse = useTemporalReuse;
                }
                if (ImGui::Checkbox("Use Sppatial Reuse", &useSpatialReuse))
                {
                    m_renderSettings().useSpatialReuse = useSpatialReuse;
                }

                if (ImGui::Checkbox("Unbiased Restir", &useUnbiased))
                {
                    m_renderSettings().useUnbiased = useUnbiased;
                }

                if (useUnbiased) {
                    if (ImGui::Checkbox("Use Visibility", &useVisibilityUnbiased))
                    {
                        m_renderSettings().useVisibilityUnbiased = useVisibilityUnbiased;
                    }
                }
                else {
                    if (ImGui::Checkbox("Use Visibility for selected candidate", &useVisibilityCandidate))
                    {
                        m_renderSettings().useVisibilityCandidate = useVisibilityCandidate;
                    }
          
                    if (ImGui::Checkbox("Use Visibility for temporal sample", &useVisibilityTemporal))
                    {
                        m_renderSettings().useVisibilityTemporal = useVisibilityTemporal;
                    }
                }
                
                if (m_renderSettings().domain == vvh::IlluminationDomain::DIRECT || m_renderSettings().domain == vvh::IlluminationDomain::COMBINED) {
                    if (ImGui::InputInt("Candidate Count for Direct Illumination", &candidateSamplesRestirDi))
                    {
                        m_renderSettings().candidateSamplesRestirDi = candidateSamplesRestirDi;
                    }
                    if (ImGui::InputInt("Number of Neighbours used for DI reuse", &spatialSamplesRestirDI))
                    {
                        m_renderSettings().spatialSamplesRestirDI = spatialSamplesRestirDI;
                    }
                    if (ImGui::InputInt("Radius used for DI spatial reuse", &spatialRadiusRestirDI))
                    {
                        m_renderSettings().spatialRadiusRestirDI = spatialRadiusRestirDI;
                    }
                }

                if (m_renderSettings().methode == vvh::RenderMethode::RESTIR) {
                    if (m_renderSettings().domain == vvh::IlluminationDomain::INDIRECT || m_renderSettings().domain == vvh::IlluminationDomain::COMBINED) {
                        if (ImGui::InputInt("Number of Neighbours used for GI reuse", &spatialSamplesRestirGI))
                        {
                            m_renderSettings().spatialSamplesRestirGI = spatialSamplesRestirGI;
                        }
                        if (ImGui::InputInt("Radius used for GI spatial reuse", &spatialRadiusRestirGI))
                        {
                            m_renderSettings().spatialRadiusRestirGI = spatialRadiusRestirGI;
                        }
                    }
                }

                if (m_renderSettings().methode == vvh::RenderMethode::RESTIRIR) {
                    if (m_renderSettings().domain == vvh::IlluminationDomain::INDIRECT || m_renderSettings().domain == vvh::IlluminationDomain::COMBINED) {
                        if (ImGui::InputInt("Candidate Count for Indirect Illumination", &candidateSamplesRestirIR))
                        {
                            m_renderSettings().candidateSamplesRestirIR = candidateSamplesRestirIR;
                        }
                        if (ImGui::InputInt("Number of Neighbours used for GI reuse", &spatialSamplesRestirIR))
                        {
                            m_renderSettings().spatialSamplesRestirIR = spatialSamplesRestirIR;
                        }
                        if (ImGui::InputInt("Radius used for GI spatial reuse", &spatialRadiusRestirIR))
                        {
                            m_renderSettings().spatialRadiusRestirIR = spatialRadiusRestirIR;
                        }
                    }
                }
                



                
            }



            
            
            
            return false;
        }

    private:
        State m_state = State::STATE_RUNNING;
        float m_time_left = c_max_time;
        int m_cubes_left = c_number_cubes;  
        vecs::Handle m_handlePlane{};
        vecs::Handle m_handleCube{};
		vecs::Handle m_cameraHandle{};
		vecs::Handle m_cameraNodeHandle{};
		float m_volume{MIX_MAX_VOLUME / 2.0};

        std::vector<std::string> renderMethodeOptions = {
            "Path Tracing",
            "Restir",
            "Restir IR",
            "IR Testing",
            "IR",
            "Restir IR No Replacment"
        };

        std::vector<std::string> replacmentMethodeOptions = {
            "Intensity",
            "PixelUsage",
            "Max Radiance",
            "Random Replacment",
            "No Replacment"
        };

        std::vector<std::string> illuminationDomainOptions = {
            "Direct and Indirect Illumination",
            "Direct Illumination Only",
            "Indirect Illumination Only"
        };

        int current_render_methode = 0;

        int current_illumination_domain = 0;

        int current_replacment_method = 0;

        vecs::Ref<vvh::VRTSettings> m_renderSettings{};
        vecs::Handle m_renderSettingsHandle{};

    };
    
    
    
    int main() {
        vve::Engine engine("My Engine", vve::RendererType::RENDERER_TYPE_RAYTRACING) ;
        MyGame mygui{engine};  
        engine.Run();
    
        return 0;
    }
    
    