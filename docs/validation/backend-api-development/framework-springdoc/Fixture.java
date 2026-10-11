package local.portbridge;
import org.springframework.boot.SpringApplication;
import org.springframework.boot.autoconfigure.SpringBootApplication;
import org.springframework.web.bind.annotation.*;
import io.swagger.v3.oas.annotations.Operation;
import io.swagger.v3.oas.annotations.tags.Tag;
import org.springdoc.core.models.GroupedOpenApi;
import org.springframework.context.annotation.Bean;
import java.util.Map;
@SpringBootApplication
@RestController
@Tag(name="用户")
public class Fixture {
 public static void main(String[] args){SpringApplication.run(Fixture.class,args);}
 @Bean public org.springframework.web.filter.OncePerRequestFilter wireLog(){
  return new org.springframework.web.filter.OncePerRequestFilter(){
   protected void doFilterInternal(jakarta.servlet.http.HttpServletRequest request,jakarta.servlet.http.HttpServletResponse response,jakarta.servlet.FilterChain chain)throws jakarta.servlet.ServletException,java.io.IOException{
    try{chain.doFilter(request,response);}finally{System.out.println("WIRE "+request.getMethod()+" "+request.getRequestURI()+" "+response.getStatus());}
   }
  };
 }
 @Bean public GroupedOpenApi users(){return GroupedOpenApi.builder().group("users").pathsToMatch("/api/users/**").build();}
 @Operation(summary="查询用户")
 @GetMapping("/api/users/{id}") public Map<String,Object> user(@PathVariable int id){return Map.of("id",id,"name","Springdoc fixture");}
}
