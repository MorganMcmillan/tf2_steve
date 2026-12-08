import java.nio.file.Files;
import java.nio.file.Path;
import java.util.*;
import net.minecraft.SharedConstants;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.server.Bootstrap;
import net.minecraft.world.level.block.Block;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.block.state.properties.Property;

/**
 * Writes the light each block emits to args[0], as {block: [{props, level}]}. Only properties that change the
 * level are listed, and only entries above 0. Run by gen_block_light.py.
 */
public class LightDump {
    @SuppressWarnings({"unchecked", "rawtypes"})
    public static void main(String[] args) throws Exception {
        SharedConstants.tryDetectVersion();
        Bootstrap.bootStrap();
        StringBuilder out = new StringBuilder("{");
        boolean firstBlock = true;
        for (Block block : BuiltInRegistries.BLOCK) {
            List<BlockState> states = block.getStateDefinition().getPossibleStates();
            if (states.stream().noneMatch(s -> s.getLightEmission() > 0)) continue;
            // A property matters if flipping it alone ever changes the level.
            List<Property<?>> relevant = new ArrayList<>();
            for (Property prop : block.getStateDefinition().getProperties()) {
                boolean matters = false;
                for (BlockState s : states) {
                    for (Object v : prop.getPossibleValues()) {
                        if (s.setValue(prop, (Comparable) v).getLightEmission() != s.getLightEmission()) matters = true;
                    }
                }
                if (matters) relevant.add(prop);
            }
            Map<String, String> entries = new LinkedHashMap<>();
            for (BlockState s : states) {
                if (s.getLightEmission() <= 0) continue;
                StringBuilder props = new StringBuilder("{");
                boolean first = true;
                for (Property prop : relevant) {
                    if (!first) props.append(",");
                    first = false;
                    props.append("\"").append(prop.getName()).append("\":\"").append(prop.getName((Comparable) s.getValue(prop))).append("\"");
                }
                props.append("}");
                entries.put(props.toString(), "{\"props\":" + props + ",\"level\":" + s.getLightEmission() + "}");
            }
            if (!firstBlock) out.append(",");
            firstBlock = false;
            out.append("\"").append(BuiltInRegistries.BLOCK.getKey(block).getPath()).append("\":[").append(String.join(",", entries.values())).append("]");
        }
        Files.writeString(Path.of(args[0]), out.append("}").toString());
    }
}
