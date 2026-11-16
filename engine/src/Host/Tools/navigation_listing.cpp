#include "Tools/Play/navigation_listing.h"

#include <cstdio>

#include "Navigation/Implementation.h"

namespace Host::Tools {

void navigationListing(LyN::Navigation::Implementation& navigation, u32 frame, f32 dt) {
    for (const LyN::Pilot::NavMesh* mesh : navigation.meshes().meshes()) {
        if (mesh->actorId() == -1 || mesh->triangleCount() == 0) continue;
        const Gear::Mat4 transform = mesh->frame();
        const LyN::Pilot::Triangle& triangle = *mesh->triangle(0);
        const LyN::Pilot::Vec4 centre =
            (mesh->vertex(triangle.v[0]) + mesh->vertex(triangle.v[1]) + mesh->vertex(triangle.v[2])) * (1.0f / 3.0f);
        LyN::Pilot::PathEndpoint endpoint;

        endpoint.pos = mesh->toWorld(centre);
        endpoint.dir = mesh->directionToWorld({0, 0, -1, 0});
        endpoint.layer = mesh->layer();
        LyN::Pilot::NavIndex projected;
        const bool hit = mesh->locate(endpoint, &projected, false);
        const Gear::Vec3 p = projected.pos.xyz();

        std::printf("%6u %7.3f nav actor %d mesh %016llX layer %u kind %d frame %.4f,%.4f,%.4f "
                    "project %d at %.4f,%.4f,%.4f\n",
                    frame, frame * dt, mesh->actorId(), (unsigned long long)mesh->id(), mesh->layer(), mesh->kind(),
                    transform.at(0, 3), transform.at(1, 3), transform.at(2, 3), int(hit), p.x, p.y, p.z);
        if (!hit) continue;

        // A short path entirely on this triangle exercises the live ABI point conversion too.
        const Gear::Vec3 from = mesh->toWorld(centre).xyz();
        const Gear::Vec3 to = mesh->toWorld((centre + mesh->vertex(triangle.v[0])) * 0.5f).xyz();
        navigation::PathRequest request;

        request.start = from;
        request.dest = to;
        request.layer = mesh->layer();
        navigation::Path* path = navigation.pathNew();
        const i32 result = path->compute(&request);
        navigation::PathPoint point;
        u32 count = 0;

        if (path->pointFirst(&point)) {
            do {
                std::printf("%6u %7.3f nav actor path %d result %d point %u at %.4f,%.4f,%.4f "
                            "up %.4f,%.4f,%.4f noactor %d\n",
                            frame, frame * dt, mesh->actorId(), result, count++, point.pos.x, point.pos.y, point.pos.z,
                            point.up.x, point.up.y, point.up.z, point.noActor);
            } while (path->pointNext(&point));
        }

        path->release();
    }
}

}  // namespace Host::Tools
